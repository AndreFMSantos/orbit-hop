# /// script
# requires-python = ">=3.10"
# dependencies = ["numpy"]
# ///
"""Bake JPL Horizons states into one Chebyshev-segment file (data/ephemeris/orbit-hop.obe).

  uv run tools/bake_ephemeris.py bake       # fetch (cached) + fit + write .obe          (~220k rows, a few minutes)
  uv run tools/bake_ephemeris.py bake_probes     # probes        (data/ephemeris/probes.obe)
  uv run tools/bake_ephemeris.py fixtures_probes # their off-node states        (core/tests/fixtures/horizons_probes.json)
  uv run tools/bake_ephemeris.py fixtures_history # off-node states 1977-2019   (core/tests/fixtures/horizons_history.json)
  uv run tools/bake_ephemeris.py fixtures   # random off-node states for the tests     (core/tests/fixtures/horizons_states.json)
  uv run tools/bake_ephemeris.py fixtures_lt # adds light-time vectors from Earth (VEC_CORR=LT) to the fixtures
  uv run tools/bake_ephemeris.py fixtures_orient # adds Horizons sub-observer lon/lat (IAU orientation oracle)
  uv run tools/bake_ephemeris.py physical   # GM and mean radius of every body, parsed from Horizons OBJ_DATA, printed for review

Requests: VECTORS, geometric states (VEC_CORR=NONE), ICRF axes, TDB, km and km/s; planets and the Sun relative to the solar-system barycentre
(500@0), moons relative to their planet. Sequential, one second apart, cached in data/ephemeris/raw/. Nothing about the user is sent.

Fit: segment length L per body (BODIES), 7 samples per segment at a uniform step h = L/6 (integer minutes), position AND velocity samples,
least squares for a degree-11 Chebyshev series per coordinate. Velocity is the analytic derivative of the fitted position.
File layout (little endian): magic "OBE1", u32 nbodies; per body: char name[16], i32 center (-1 = barycentre, else index in this file),
f64 seg_seconds, i64 t0_seconds (past J2000 TDB), u32 nseg, u32 ncoef; then nseg x 3 x ncoef f64 coefficients in km.
"""
import json, math, random, re, struct, sys, time, urllib.parse, urllib.request
from datetime import datetime, timedelta
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
RAW = ROOT / "data" / "ephemeris" / "raw"
OUT = ROOT / "data" / "ephemeris" / "orbit-hop.obe"
FIX = Path(__file__).resolve().parents[1] / "core" / "tests" / "fixtures" / "horizons_states.json"
API = "https://ssd.jpl.nasa.gov/api/horizons.api"

T0_JD = 2443144.5            # 1977-01-01 00:00 TDB
T0_DT = datetime(1977, 1, 1)
SPAN_DAYS = 23010            # to 2040-01-01
J2000_JD = 2451545.0
NCOEF = 12

# key, Horizons id, centre key (None = barycentre), segment length in days. Planet *centres* wobble around their system barycentre with the periods
# of their moons, so planets get short segments. They are baked as absolute (barycentre-centred) series, NOT as offsets from a smooth barycentre
# series: Horizons' own body-centre states for Uranus and Neptune (satellite kernels) drift from "DE441 barycentre + offset" by 0.7 to 2.7 km
# per... (700 km in 2020 growing to 2700 km in 2039 for Uranus), so only the direct state reproduces what Horizons returns for the planet itself.
BODIES = [
    ("sun", "10", None, 22.0), ("mercury", "199", None, 11.0), ("venus", "299", None, 28.0), ("mars", "499", None, 86.0),
    ("earth", "399", None, 6.83), ("jupiter", "599", None, 0.44), ("saturn", "699", None, 1.0), ("uranus", "799", None, 0.6),
    ("neptune", "899", None, 1.47), ("pluto", "999", None, 1.6),
    ("moon", "301", "earth", 6.83), ("io", "501", "jupiter", 0.44), ("europa", "502", "jupiter", 0.89), ("ganymede", "503", "jupiter", 1.79),
    ("callisto", "504", "jupiter", 2.1), ("titan", "606", "saturn", 3.99), ("triton", "801", "neptune", 1.47), ("charon", "901", "pluto", 1.6),
]
IDS = {k: i for k, i, _, _ in BODIES}


def horizons(params, tries=4):
    base = {"format": "json", "OBJ_DATA": "NO", "MAKE_EPHEM": "YES", "EPHEM_TYPE": "VECTORS", "REF_PLANE": "FRAME", "REF_SYSTEM": "ICRF",
            "VEC_TABLE": "2", "VEC_CORR": "NONE", "OUT_UNITS": "KM-S", "CSV_FORMAT": "YES", "TIME_TYPE": "TDB"}
    base.update(params)
    url = API + "?" + urllib.parse.urlencode({k: (f"'{v}'" if k in ("COMMAND", "CENTER", "START_TIME", "STOP_TIME", "STEP_SIZE", "TLIST") else v) for k, v in base.items()})
    for n in range(tries):
        try:
            with urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "orbit-hop-bake/1.0"}), timeout=120) as r:
                txt = json.load(r).get("result", "")
            if "$$SOE" in txt:
                return txt
            raise RuntimeError(txt[:300])
        except Exception as e:  # noqa: BLE001
            print("  retry", n, e, file=sys.stderr)
            time.sleep(5 * (n + 1))
    raise SystemExit("Horizons request failed: " + url)


def rows(txt):
    body = txt.split("$$SOE")[1].split("$$EOE")[0].strip().splitlines()
    return np.array([[float(x) for x in l.split(",")[2:8]] for l in body if l.strip()])


def center_arg(c):
    return "500@" + (IDS[c] if c else "0")


def fmt(dt):
    return dt.strftime("%Y-%m-%d %H:%M")


def plan(L):
    h = max(1, round(L * 240))            # minutes: L/6 days = L*240 min
    seg_min = 6 * h
    nseg = math.ceil(SPAN_DAYS * 1440 / seg_min)
    return h, seg_min, nseg


def fetch_body(key, hid, ctr, L):
    h, seg_min, nseg = plan(L)
    n = nseg * 6 + 1
    RAW.mkdir(parents=True, exist_ok=True)
    out, j = [], 0
    while j < n:
        j1 = min(n - 1, j + 19999)
        cache = RAW / f"{key}_{int(T0_JD)}_{h}_{j}_{j1}.csv"  # the start date is part of the name: rows of another span are never reused
        if cache.exists():
            a = np.loadtxt(cache, delimiter=",")
        else:
            txt = horizons({"COMMAND": hid, "CENTER": center_arg(ctr), "START_TIME": fmt(T0_DT + timedelta(minutes=j * h)),
                            "STOP_TIME": fmt(T0_DT + timedelta(minutes=j1 * h)), "STEP_SIZE": f"{h} min"})
            a = rows(txt)
            np.savetxt(cache, a, delimiter=",", fmt="%.17g")
            time.sleep(1.0)
        if len(a) != j1 - j + 1:
            raise SystemExit(f"{key}: expected {j1 - j + 1} rows, got {len(a)}")
        out.append(a)
        j = j1 + 1
    return np.vstack(out), h, seg_min, nseg


def cheb_fit(samples, seg_seconds):
    """samples: 7 x 6 (km, km/s) at x = -1 + k/3. Returns 3 x NCOEF coefficients (km)."""
    x = np.linspace(-1, 1, 7)
    V = np.polynomial.chebyshev.chebvander(x, NCOEF - 1)
    dV = np.zeros_like(V)
    for n in range(NCOEF):
        c = np.zeros(NCOEF); c[n] = 1
        dV[:, n] = np.polynomial.chebyshev.chebval(x, np.polynomial.chebyshev.chebder(c)) if n > 0 else 0.0
    A = np.vstack([V, dV])
    coef = np.zeros((3, NCOEF))
    for ax in range(3):
        b = np.concatenate([samples[:, ax], samples[:, 3 + ax] * seg_seconds / 2])
        coef[ax] = np.linalg.lstsq(A, b, rcond=None)[0]
    return coef


def bake():
    names = [k for k, *_ in BODIES]
    blobs = []
    for key, hid, ctr, L in BODIES:
        print("fetching", key, flush=True)
        data, h, seg_min, nseg = fetch_body(key, hid, ctr, L)
        seg_s = seg_min * 60
        coefs = np.zeros((nseg, 3, NCOEF))
        for s in range(nseg):
            coefs[s] = cheb_fit(data[6 * s: 6 * s + 7], seg_s)
        t0 = int(round((T0_JD - J2000_JD) * 86400))
        hdr = struct.pack("<16si", key.encode().ljust(16, b"\0"), names.index(ctr) if ctr else -1)
        hdr += struct.pack("<dqII", float(seg_s), t0, nseg, NCOEF)
        blobs.append(hdr + coefs.astype("<f8").tobytes())
        print(f"  {key}: {nseg} segments of {seg_min / 1440:.3f} d, {len(data)} rows")
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_bytes(b"OBE1" + struct.pack("<I", len(blobs)) + b"".join(blobs))
    print("wrote", OUT, OUT.stat().st_size, "bytes")


def fixtures(per_body=10):
    rng = random.Random(20261123)
    res = {"source": "JPL Horizons API, VECTORS, VEC_CORR=NONE, ICRF axes, TDB, km and km/s; planets/Sun about the barycentre, moons about their planet",
           "unit": "km, km/s", "bodies": {}}
    for key, hid, ctr, _ in BODIES:
        jds = sorted(round(rng.uniform(T0_JD + 3, T0_JD + SPAN_DAYS - 3), 6) for _ in range(per_body))
        txt = horizons({"COMMAND": hid, "CENTER": center_arg(ctr), "TLIST": " ".join(f"{j:.6f}" for j in jds)})
        a = rows(txt)
        res["bodies"][key] = {"center": ctr, "samples": [{"t": round((j - J2000_JD) * 86400, 3), "state": [float(v) for v in r]} for j, r in zip(jds, a)]}
        print("fixture", key)
        time.sleep(1.0)
    FIX.parent.mkdir(parents=True, exist_ok=True)
    FIX.write_text(json.dumps(res, separators=(",", ":")))
    print("wrote", FIX, FIX.stat().st_size, "bytes")


def fixtures_history(per_body=10):
    """Off-node states over the years added before 2020, in the shape of the "bodies" section of horizons_states.json."""
    rng = random.Random(19770101)
    lo, hi = T0_JD + 3, 2458845.5  # 1977-01-04 .. 2019-12-28
    res = {"source": "JPL Horizons API, VECTORS, VEC_CORR=NONE, ICRF axes, TDB", "unit": "km, km/s", "bodies": {}}
    for key, hid, ctr, _ in BODIES:
        jds = sorted(round(rng.uniform(lo, hi), 6) for _ in range(per_body))
        a = rows(horizons({"COMMAND": hid, "CENTER": center_arg(ctr), "TLIST": " ".join(f"{j:.6f}" for j in jds)}))
        res["bodies"][key] = {"center": ctr, "samples": [{"t": round((j - J2000_JD) * 86400, 3), "state": [float(v) for v in r]} for j, r in zip(jds, a)]}
        print("history fixture", key)
        time.sleep(1.0)
    out = FIX.with_name("horizons_history.json")
    out.write_text(json.dumps(res, separators=(",", ":")))
    print("wrote", out, out.stat().st_size, "bytes")


def fixtures_lt(per_body=6):
    """Light-time-corrected geometric vectors from Earth's centre (VEC_CORR=LT): target at t - tau seen from Earth at t."""
    rng = random.Random(20261124)
    data = json.loads(FIX.read_text())
    data["lt_from_earth"] = {}
    for key in ("sun", "moon", "mars", "jupiter", "neptune"):
        jds = sorted(round(rng.uniform(T0_JD + 3, T0_JD + SPAN_DAYS - 3), 6) for _ in range(per_body))
        txt = horizons({"COMMAND": IDS[key], "CENTER": "500@399", "VEC_CORR": "LT", "TLIST": " ".join(f"{j:.6f}" for j in jds)})
        a = rows(txt)
        data["lt_from_earth"][key] = [{"t": round((j - J2000_JD) * 86400, 3), "state": [float(v) for v in r]} for j, r in zip(jds, a)]
        print("lt fixture", key)
        time.sleep(1.0)
    FIX.write_text(json.dumps(data, separators=(",", ":")))
    print("wrote", FIX, FIX.stat().st_size, "bytes")


def fixtures_orient(per_body=8):
    """Sub-observer longitude/latitude (Horizons OBSERVER table, quantity 14, light-time corrected) for the IAU orientation test.
    The observer is Earth's centre (the Moon's centre for Earth)."""
    rng = random.Random(20261125)
    data = json.loads(FIX.read_text())
    data["sub_observer"] = {}
    for key in ("sun", "mercury", "venus", "earth", "moon", "mars", "jupiter", "saturn", "uranus", "neptune",
                "io", "europa", "ganymede", "callisto", "titan", "triton", "pluto", "charon"):
        obs = "moon" if key == "earth" else "earth"
        jds = sorted(round(rng.uniform(T0_JD + 3, T0_JD + SPAN_DAYS - 3), 6) for _ in range(per_body))
        url = API + "?" + urllib.parse.urlencode({"format": "json", "COMMAND": f"'{IDS[key]}'", "OBJ_DATA": "NO", "MAKE_EPHEM": "YES", "EPHEM_TYPE": "OBSERVER",
                                                  "CENTER": f"'500@{IDS[obs]}'", "TLIST": "'" + " ".join(f"{j:.6f}" for j in jds) + "'", "QUANTITIES": "14",
                                                  "ANG_FORMAT": "DEG", "CSV_FORMAT": "YES", "TIME_TYPE": "TT"})
        txt = json.load(urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "orbit-hop-bake/1.0"}), timeout=60))["result"]
        body = txt.split("$$SOE")[1].split("$$EOE")[0].strip().splitlines()
        vals = [[float(x) for x in l.split(",")[3:5]] for l in body]
        data["sub_observer"][key] = {"observer": obs, "samples": [{"t": round((j - J2000_JD) * 86400, 3), "lon": v[0], "lat": v[1]} for j, v in zip(jds, vals)]}
        print("orientation fixture", key)
        time.sleep(1.0)
    FIX.write_text(json.dumps(data, separators=(",", ":")))
    print("wrote", FIX, FIX.stat().st_size, "bytes")


# ---- probes --------------------------------------------------------------------------------------------------------------------------------
PROBES_OUT = OUT.with_name("probes.obe")
# key, Horizons id, first and last minute with data (TDB, inside what Horizons has), cruise segment in minutes, closest approaches (TDB)
PROBES = [
    ("voyager1", "-31", datetime(1977, 9, 5, 14, 0), datetime(2040, 1, 1), 8 * 1440, [("jupiter", datetime(1979, 3, 5, 12, 5)), ("saturn", datetime(1980, 11, 12, 23, 46))]),
    ("voyager2", "-32", datetime(1977, 8, 20, 15, 33), datetime(2040, 1, 1), 8 * 1440,
     [("jupiter", datetime(1979, 7, 9, 22, 30)), ("saturn", datetime(1981, 8, 26, 3, 25)), ("uranus", datetime(1986, 1, 24, 18, 0)), ("neptune", datetime(1989, 8, 25, 3, 57))]),
    ("newhorizons", "-98", datetime(2006, 1, 19, 19, 52), datetime(2040, 1, 1), 8 * 1440, [("jupiter", datetime(2007, 2, 28, 5, 45)), ("pluto", datetime(2015, 7, 14, 11, 50))]),
    ("parker", "-96", datetime(2018, 8, 12, 8, 17), datetime(2030, 1, 1), 180, []),
    ("jwst", "-170", datetime(2021, 12, 25, 13, 2), datetime(2031, 11, 16), 1440, []),
]
LAUNCH = [(3, 30), (30, 360)]          # (first N days, segment minutes)
FLYBY = [(30, 360), (1, 60)]           # (+- N days, segment minutes), relative to the planet
FLYBY_DAYS = FLYBY[0][0]


def chunks(start, end, seg_min, flybys):
    """(a, nseg, segment minutes, planet or None): series that cover the data. Flyby series are about the planet; where series of one kind
    overlap, the shortest segment wins."""
    def cover(a, b, m, planet=None):
        n = int((b - a).total_seconds() // (m * 60))
        out = [(a, n, m, planet)] if n > 0 else []
        if a + timedelta(minutes=n * m) < b:                  # the remainder: one segment ending exactly at b
            out.append((b - timedelta(minutes=m), 1, m, planet))
        return out
    out = []
    for days, m in LAUNCH:
        out += cover(start, start + timedelta(days=days), m)
    out += cover(start + timedelta(days=LAUNCH[-1][0]), end, seg_min)
    for planet, when in flybys:
        for days, m in FLYBY:
            out += cover(when - timedelta(days=days), when + timedelta(days=days), m, planet)
    return out


def fetch_chunk(key, hid, a, nseg, seg_min, center):
    h = seg_min // 6
    n = nseg * 6 + 1
    out, j = [], 0
    while j < n:
        j1 = min(n - 1, j + 19999)
        cache = RAW / f"probe_{key}_{center}_{a:%Y%m%d%H%M}_{h}_{j}_{j1}.csv"
        if cache.exists():
            d = np.loadtxt(cache, delimiter=",", ndmin=2)
        else:
            d = rows(horizons({"COMMAND": hid, "CENTER": "500@" + center, "START_TIME": fmt(a + timedelta(minutes=j * h)),
                               "STOP_TIME": fmt(a + timedelta(minutes=j1 * h)), "STEP_SIZE": f"{h} min"}))
            np.savetxt(cache, d, delimiter=",", fmt="%.17g")
            time.sleep(1.0)
        if len(d) != j1 - j + 1:
            raise SystemExit(f"{key} {a}: expected {j1 - j + 1} rows, got {len(d)}")
        out.append(d)
        j = j1 + 1
    return np.vstack(out)


def bake_probes():
    RAW.mkdir(parents=True, exist_ok=True)
    blobs = []
    for key, hid, start, end, seg_min, flybys in PROBES:
        total = 0
        for a, nseg, m, planet in chunks(start, end, seg_min, flybys):
            data = fetch_chunk(key, hid, a, nseg, m, IDS[planet] if planet else "0")
            name = f"{key}:{[k for k, *_ in BODIES].index(planet)}" if planet else key  # the number is the body's place in BODIES
            coefs = np.array([cheb_fit(data[6 * s: 6 * s + 7], m * 60) for s in range(nseg)])
            t0 = int(round((a - datetime(2000, 1, 1, 12)).total_seconds()))
            hdr = struct.pack("<16si", name.encode().ljust(16, b"\0"), -1) + struct.pack("<dqII", float(m * 60), t0, nseg, NCOEF)
            blobs.append(hdr + coefs.astype("<f8").tobytes())
            total += nseg
        print(f"  {key}: {total} segments", flush=True)
    PROBES_OUT.write_bytes(b"OBE1" + struct.pack("<I", len(blobs)) + b"".join(blobs))
    print("wrote", PROBES_OUT, PROBES_OUT.stat().st_size, "bytes")


def fixtures_probes(cruise=30, per_flyby=12):
    """"near" = within a day of a flyby (state about the planet, "body") or in the first three days after launch. Cruise times avoid the flyby windows."""
    rng = random.Random(19770905)
    jd = lambda t: J2000_JD + (t - datetime(2000, 1, 1, 12)).total_seconds() / 86400
    res = {"source": "JPL Horizons API, VECTORS, VEC_CORR=NONE, ICRF axes, TDB; about the barycentre, or about \"body\" when given", "unit": "km, km/s", "probes": {}}
    for key, hid, start, end, _, flybys in PROBES:
        samples = []

        def get(jds, center, near, body=None):
            jds = sorted(round(j, 6) for j in jds)
            a = rows(horizons({"COMMAND": hid, "CENTER": "500@" + center, "TLIST": " ".join(f"{j:.6f}" for j in jds)}))
            for j, r in zip(jds, a):
                s = {"t": round((j - J2000_JD) * 86400, 3), "near": near, "state": [float(v) for v in r]}
                if body:
                    s["body"] = body
                samples.append(s)
            time.sleep(1.0)

        picks = []
        while len(picks) < cruise:
            j = rng.uniform(jd(start) + 3, jd(end) - 0.01)
            if all(abs(j - jd(w)) > FLYBY_DAYS for _, w in flybys):
                picks.append(j)
        get(picks, "0", 0)
        get([rng.uniform(jd(start) + 0.05, jd(start) + 3) for _ in range(6)], "0", 1)
        for planet, when in flybys:
            get([rng.uniform(jd(when) - 1, jd(when) + 1) for _ in range(per_flyby)], IDS[planet], 1, planet)
        res["probes"][key] = {"samples": samples}
        print("probe fixture", key)
    out = FIX.with_name("horizons_probes.json")
    out.write_text(json.dumps(res, separators=(",", ":")))
    print("wrote", out, out.stat().st_size, "bytes")


def physical():
    for key, hid, _, _ in BODIES:
        if key.endswith("bary") or key == "emb":
            continue
        url = API + "?" + urllib.parse.urlencode({"format": "json", "COMMAND": f"'{hid}'", "OBJ_DATA": "YES", "MAKE_EPHEM": "NO"})
        txt = json.load(urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "orbit-hop-bake/1.0"}), timeout=60))["result"]
        gm = re.search(r"GM[^=\n]*?km\^3/s\^2\)?\s*=\s*([0-9.]+)", txt)
        rad = (re.search(r"(?:Vol\. [Mm]ean [Rr]adius|Mean [Rr]adius)[^=\n]*=\s*([0-9.]+)", txt) or re.search(r"Radius \(km[^)]*\)\s*=\s*([0-9.]+)", txt)
               or re.search(r"Radius \(IAU\), km\s*=\s*([0-9.]+)", txt))
        print(f"{key:9s} GM {gm.group(1) if gm else '?':>16s} km^3/s^2   mean radius {rad.group(1) if rad else '?':>8s} km")
        time.sleep(1.0)


if __name__ == "__main__":
    {"bake": bake, "bake_probes": bake_probes, "fixtures_probes": fixtures_probes, "fixtures_history": fixtures_history, "fixtures": fixtures, "fixtures_lt": fixtures_lt, "fixtures_orient": fixtures_orient, "physical": physical}.get(sys.argv[1] if len(sys.argv) > 1 else "", lambda: sys.exit(__doc__))()
