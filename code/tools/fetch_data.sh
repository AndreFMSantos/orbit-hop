#!/usr/bin/env bash
# Fetches all runtime data for orbit-hop (sky map, surface textures, and JPL Horizons ephemeris).
# Kept separate from CMake/build so compilation stays fast, offline-friendly, and reproducible.
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
DATA_DIR="$(cd "$here/../.." && pwd)/data"
# a pinned tag, never "latest": the checksums below belong to these files
RELEASE_URL="${OHOP_RELEASE_URL:-https://github.com/AndreFMSantos/orbit-hop/releases/download/v3.0.0}"
OBE_SHA="b00660ad65271ec284857bc25c505095f286b660fd1be5924a521f26ff0b65f8"
PROBES_SHA="d69d3b0f7799e6836b3c5aed9eed198b7637726a8c547afd855fd2bfab8c816b"
MOONS_SHA="b81a878a92c97f43de471213629d1f3c77e4888f2b96f87b59d28fc93953a981"  # v3: the 13 small moons (Phobos ... Oberon), 90 MB
OBE_PATH="$DATA_DIR/ephemeris/orbit-hop.obe"
PROBES_PATH="$DATA_DIR/ephemeris/probes.obe"
MOONS_PATH="$DATA_DIR/ephemeris/moons.obe"

sum() { if command -v sha256sum >/dev/null; then sha256sum "$1" | cut -d' ' -f1; else shasum -a 256 "$1" | cut -d' ' -f1; fi; }

echo "==> [1/3] Fetching HDR sky map (NASA SVS Deep Star Maps 2020)..."
"$here/fetch_sky.sh"

echo "==> [2/3] Fetching surface textures (Solar System Scope + NASA/USGS)..."
"$here/fetch_textures.sh"

echo "==> [3/3] Fetching JPL Horizons ephemerides (bodies, small moons and probes, 1977-2040)..."
mkdir -p "$DATA_DIR/ephemeris"

# fetch <path> <asset name> <sha256> <bake command>: keep a file with the right checksum, else download it, else bake it
fetch() {
  if [ "${OHOP_FROM_SOURCE:-0}" != "1" ]; then
    if [ -s "$1" ] && [ "$(sum "$1")" = "$3" ]; then echo "ok: $1 already exists"; return; fi
    if curl -fsSL -o "$1.part" "$RELEASE_URL/$2"; then
      if [ "$(sum "$1.part")" = "$3" ]; then mv "$1.part" "$1"; echo "downloaded and verified: $1"; return; fi
      echo "warning: $2 sha256 mismatch from the release, baking instead" >&2
    fi
    rm -f "$1.part"
  fi
  command -v uv >/dev/null 2>&1 || { echo "error: 'uv' is required to bake $1 when the release download is unavailable." >&2; exit 1; }
  uv run "$here/bake_ephemeris.py" "$4"
}
fetch "$OBE_PATH" orbit-hop-v2.obe "$OBE_SHA" bake
fetch "$PROBES_PATH" probes.obe "$PROBES_SHA" bake_probes
fetch "$MOONS_PATH" moons.obe "$MOONS_SHA" bake_moons  # baking it instead asks Horizons for ~2.1 million rows

echo "==> Done. All orbit-hop data is ready in data/."
