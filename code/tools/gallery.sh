#!/usr/bin/env bash
# Renders the gallery stills (1600x900) with the built binary and converts them to JPEG. Needs data/ (ephemeris, textures, sky) and ffmpeg.
#   tools/gallery.sh [outdir]      default: ../publish/gallery
set -euo pipefail
cd "$(dirname "$0")/.."
BIN=${BIN:-build/app/orbit-hop}
OUT=${1:-../publish/gallery}
mkdir -p "$OUT"
TMP=$(mktemp -d)
shot() {  # name, args...
  local name=$1; shift
  "$BIN" "$@" --w 1600 --h 900 --shot "$TMP/$name.png" >/dev/null
  ffmpeg -y -loglevel error -i "$TMP/$name.png" -q:v 2 "$OUT/$name.jpg"
  echo "  $name"
}
shot earth-from-orbit   --body earth --date 2026-11-23 --dist 1.8 --fov 50
shot earth-night        --body earth --date 2026-11-23 --dist 1.6 --fov 60 --phase 90 --inc 40 --stops 4
shot eclipse-2026-08-12 --body earth --date "2026-08-12 17:47:05" --over 65.3,-25.7 --dist 1.5 --fov 50
shot saturn-rings       --body saturn --date 2032-03-01 --dist 4 --inc 20 --fov 50 --stops 3
shot jupiter            --body jupiter --date 2026-11-23 --dist 3 --fov 40 --stops 3
shot mars-dust          --body mars --date 2026-11-23 --dist 1.5 --fov 50 --stops 3
shot hop-cruise         --hop earth:jupiter --at 0.5 --fov 90
shot hop-braking        --hop earth:jupiter --at 0.93 --fov 90 --stops 1
# v3: the spacecraft models (metered like the window, so Voyager 1, 173 au out, is not black)
shot iss-model          --date "2026-12-19 11:35" --craft iss --auto-exposure
shot hubble-model       --date "2026-12-19 12:00" --craft hubble --auto-exposure
shot voyager1-model     --date "2026-12-19 12:00" --craft voyager1 --auto-exposure
rm -rf "$TMP"
echo "gallery in $OUT"
