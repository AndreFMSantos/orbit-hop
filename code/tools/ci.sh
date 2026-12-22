#!/usr/bin/env bash
# What CI runs, and what anyone can run on a fresh clone before fetching the data: check the dependencies, build, then the tests that need no
# data: the core physics tests and a GPU smoke test (a still of the Earth and the ISS model, validation layers on, any Vulkan 1.3 device; Mesa's
# lavapipe in CI). The full GPU selftest needs data/ (tools/fetch_data.sh) and runs with plain `ctest`.
set -euo pipefail
cd "$(dirname "$0")/.."
tools/check_deps.sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j "$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)"
ctest --test-dir build --output-on-failure -LE needs_data
