#!/usr/bin/env bash
# Frame-cost benchmark on fixed scenes (headless, no window): GPU passes from timestamps, CPU work per frame (scene parameters, overlay).
# Usage: tools/bench.sh [WxH] [frames]     e.g. tools/bench.sh 3840x2160 120
# Another GPU: VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/radeon_icd.json tools/bench.sh
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
bin="${OHOP_BIN:-$here/../build/app/orbit-hop}"
size="${1:-3840x2160}"; frames="${2:-120}"
w="${size%x*}"; h="${size#*x}"
out="$(mktemp -d)"; trap 'rm -rf "$out"' EXIT
date="2026-12-19 12:00"
run() {  # name, then scene options
  local name="$1"; shift
  local line
  line=$("$bin" --date "$date" "$@" --w "$w" --h "$h" --shot "$out/$name.png" --bench "$frames" 2>/dev/null | grep '^bench') || { echo "$name: failed"; return; }
  printf '%-14s %s\n' "$name" "${line#*: }"
}
run earth-3R      --body earth --dist 3
run earth-limb    --body earth --dist 1.2 --lat 10
run saturn-rings  --body saturn --dist 3 --lat 20
run jupiter-moons --body jupiter --view moons
run system        --body earth --view system
run hop-cruise    --hop earth:jupiter --at 0.5
