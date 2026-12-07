# P3: real positions, orientation, textures

Status: done on omarchy, 2026-11-23. Positions come from JPL Horizons; the mean-element orbits of P2 remain as a fallback (`--no-ephemeris`).

## Pipeline
`tools/bake_ephemeris.py bake` -> `data/ephemeris/orbit-hop.obe` (18 series, 2020-2040, 26.7 MB) -> `core/include/ohop/ephemeris.hpp` -> `bodies::state()`.
- Horizons VECTORS, `VEC_CORR=NONE`, ICRF axes, TDB. Planets and the Sun about the barycentre, moons about their planet. Sequential requests 1 s apart, cached.
- Per body a segment length chosen from the shortest relevant period (a planet *centre* wobbles with its moons: Jupiter 0.44 d, Saturn 1 d, Uranus 0.6 d, Neptune 1.47 d, Earth 6.83 d, Pluto 1.6 d); 7 uniform samples per segment with position **and** velocity, least-squares Chebyshev of degree 11, velocity = analytic derivative.
- Dates outside the span are clamped with a visible notice (`Session::set_epoch`); the evaluator refuses to extrapolate.
- Catalogue grew to 18 bodies: Sun, 8 planets, Pluto, Moon, Io, Europa, Ganymede, Callisto, Titan, Triton, Charon. Phobos, Deimos and the small Saturnian/Uranian moons are deferred (Phobos alone would need ~230k rows for 10 years).

## Oracles (core: 46 test cases, 9857 assertions, ASan/UBSan clean)
| Check | Result |
|---|---|
| Horizons states at 10 random off-node times per body (180 samples) | planets < 51 m, Sun 6 mm, Moon 0.6 m, Galilean moons and Titan < 67 m, Triton 3 m, Charon 9 cm (plan limits: 1 km / 5 km) |
| Segment joins | jump at boundaries < 10 m (worst measured 2.4 m) |
| Light time from Earth vs Horizons `VEC_CORR=LT` (Sun, Moon, Mars, Jupiter, Neptune) | Moon 0.4 m, Sun 12 m, Mars 49 m, Jupiter 11 m, Neptune 206 m |
| Light-time solver vs closed form (static, receding d0/(c+v), approaching at 0.3 c) | exact to 1e-13 |
| IAU orientation: sub-observer longitude/latitude vs Horizons OBSERVER table, light-time corrected | longitude within 0.0005 deg for Venus, Uranus, Neptune, Mars, Saturn, Jupiter 0.005, Mercury 0.011, Moon 0.003, Earth 0.12 (no nutation); latitude within 0.25 deg after the planetographic conversion |
| Total solar eclipse 2026-08-12 (NASA Besselian elements) | gamma 0.8972 vs 0.8978; greatest eclipse 35 s from 17:47:05.2 TDT |
| Texture decode | half <-> float exhaustive, sRGB LUT, linear-light box filter, PNG round trip |

## Findings worth keeping
1. **The camera was mirrored (P1 and P2).** The basis satisfied `right x up = fwd`, which is a left-handed frame. Every CPU-vs-GPU test passed because both sides shared the convention. The Earth texture exposed it: Australia drawn with Indonesia on its east and New Zealand on its west. Fixed in `look_at` and `orbit_camera.hpp`; the new test `handedness` encodes two real-world facts (from outside, east is right; from inside, right ascension grows to the left). The sky map was mirrored in P1/P2 renders as well.
2. **Horizons is not self-consistent for Uranus and Neptune.** The direct state of body 799 differs from "barycentre 7 + offset 799-7" by 700 km (2020) growing to 2700 km (2039); Neptune by 150-550 km. So planets are baked as direct (barycentre-centred) series, not as offsets from a smooth system-barycentre series. Found when the light-time oracle showed 553 km for Neptune and 2425 km for Uranus.
3. **The eclipse instant is a poor oracle.** Near greatest eclipse the miss distance changes by 0.1 km over 35 s, so any sub-kilometre difference in the Moon position moves the minimum by tens of seconds; gamma (4 km from NASA's value, whose elements use VSOP87/ELP2000-85) is the real check. My first reference time came from memory and was wrong; the NASA Besselian page gives 17:47:05.2 TDT.
4. The ray-sphere discriminant cancellation of P2 (see 02-on-rails.md) is the same class of problem: tests that know a real answer find what self-consistent tests cannot.

## Orientation, textures, overlay
- `orientation.hpp`: IAU pole and prime meridian (NAIF pck00011.tpc values), linear terms plus the periodic terms that matter: Moon (13 angles, up to 3.9 deg in W), Mars (3 terms, up to 1.6 deg; without them Mars was 1.06 deg off), Neptune.
- Textures: Solar System Scope, CC BY 4.0 (licence statement read on the publisher's page, 2026-11-23); `tools/fetch_textures.sh`; 4096-wide RGBA16F with a GPU mip chain, loaded when the body is selected (0.16-0.32 s). The shader keeps the texture colours but rescales so that the mean equals the Bond albedo (physical brightness unchanged). LOD from the analytic pixel footprint, so there is no seam artefact at longitude +-180.
- Overlay (ImGui): osculating orbit lines (moons of the current body, its own orbit, optional planet orbits) from `kepler::orbit_shape`, and labels with distance. Positions are geometric; the light-time retardation of what is drawn arrives with P4.
- Not done (moved): rings and atmospheres (P5), textures for moons and Pluto, other bodies drawn as spheres (P4 renders several bodies).

## Run
```bash
uv run tools/bake_ephemeris.py bake && uv run tools/bake_ephemeris.py fixtures   # (+ fixtures_lt, fixtures_orient)
tools/fetch_textures.sh
./build/app/orbit-hop --body earth --date 2026-11-23 --shot /tmp/earth.png
```
