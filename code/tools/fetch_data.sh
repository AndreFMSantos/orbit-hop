#!/usr/bin/env bash
# Fetches all runtime data for orbit-hop (sky map, surface textures, and JPL Horizons ephemeris).
# Kept separate from CMake/build so compilation stays fast, offline-friendly, and reproducible.
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
DATA_DIR="$(cd "$here/../.." && pwd)/data"
RELEASE_URL="${OHOP_RELEASE_URL:-https://github.com/AndreFMSantos/orbit-hop/releases/latest/download}"
OBE_SHA="087b444c5d2e709f2c0104df02e514f6b905241e32fef7c32c04cd7639963224"
OBE_PATH="$DATA_DIR/ephemeris/orbit-hop.obe"

sum() { if command -v sha256sum >/dev/null; then sha256sum "$1" | cut -d' ' -f1; else shasum -a 256 "$1" | cut -d' ' -f1; fi; }

echo "==> [1/3] Fetching HDR sky map (NASA SVS Deep Star Maps 2020)..."
"$here/fetch_sky.sh"

echo "==> [2/3] Fetching surface textures (Solar System Scope + NASA/USGS)..."
"$here/fetch_textures.sh"

echo "==> [3/3] Fetching JPL Horizons ephemeris (2020-2040)..."
mkdir -p "$DATA_DIR/ephemeris"
if [ "${OHOP_FROM_SOURCE:-0}" != "1" ] && [ -s "$OBE_PATH" ]; then
  echo "ok: $OBE_PATH already exists"
elif [ "${OHOP_FROM_SOURCE:-0}" != "1" ] && curl -fsSL -o "$OBE_PATH.part" "$RELEASE_URL/orbit-hop.obe"; then
  if [ "$(sum "$OBE_PATH.part")" = "$OBE_SHA" ]; then
    mv "$OBE_PATH.part" "$OBE_PATH"
    echo "downloaded and verified: $OBE_PATH"
  else
    echo "warning: orbit-hop.obe sha256 mismatch from Release, falling back to bake" >&2
    rm -f "$OBE_PATH.part"
  fi
fi

if [ ! -s "$OBE_PATH" ]; then
  echo "==> Baking JPL Horizons ephemeris from source..."
  if command -v uv >/dev/null 2>&1; then
    uv run "$here/bake_ephemeris.py" bake
  else
    echo "error: 'uv' is required to run bake_ephemeris.py when the Release download is unavailable." >&2
    exit 1
  fi
fi

echo "==> Done. All orbit-hop data is ready in data/."
