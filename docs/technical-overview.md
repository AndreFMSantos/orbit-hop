# orbit-hop — Technical Overview

Detailed technical reference companion to the top-level [README](../README.md): full capability breakdown, independent physics validation table, build and source-regeneration instructions, CLI reference, and repository layout.

---

## Capabilities

- **Always in orbit, never rolled.** Pick a body; the camera circles it (one turn in 4 minutes by default, the same at every zoom; a real Keplerian orbit is an option). The camera is a latitude and a longitude about the body's pole, so no gesture can tilt the horizon. Left drag turns the planet like a globe, right drag looks around, the wheel zooms smoothly from a planet out to `800 au` (`150 au` in what-if mode), a click selects, and three buttons (keys `1 2 3`) frame the planet, the planet with its moons, or the solar system. Bodies too small to see become labelled markers; orbit lines are the real osculating conics and pass through the body.
- **Sunlit objects are metered, the sky is not.** In the window an automatic exposure scales only reflected light, rings, and atmospheres (like a camera metering the planet in focus); the sky never changes. When the Sun itself is in focus in the window, a metered solar filter reveals `8k_sun.jpg` with limb darkening instead of clipping to white. Command-line renders stay physical unless `--auto-exposure`.
- **Real positions (1977–2040).** 18 bodies (Sun, planets, Pluto, the Moon, the Galilean moons, Titan, Triton, Charon) from JPL Horizons, Chebyshev-fitted (planets within `51 m` of Horizons, the Moon within `0.6 m`), IAU rotation of each body, and texture maps for all 18 (planets: Solar System Scope, CC BY 4.0; Pluto, Charon, Io, Europa, Ganymede, Callisto, Titan, Triton: NASA/USGS Astrogeology mosaics, public domain; see [CREDITS.md](../CREDITS.md)).
- **Deep-space probes and flyby jumps.** Voyager 1 and 2, New Horizons, Parker Solar Probe (to 2030), and JWST (to 2031-11-16) from JPL Horizons (`probes.obe`), drawn as markers with age-faded trajectories since launch. The **Probes** menu frames them all (`--view probes`) or jumps to any of 8 historic flybys (`--event 1..8`). Near a flyby, probe trajectories are stored relative to the target planet and blended into the barycentric track over 5–30 days so closest approaches match our planet ephemeris. You can also click and orbit right around any probe marker (minimum distance `100 km`). Probes are hidden in what-if runs and cannot be hop destinations.
- **ISS, Hubble, and surface landmarks.** Near-Earth tracking for the International Space Station (NORAD `25544`) and Hubble Space Telescope (`20580`) using a pure C++20 WGS-72 SGP4 propagator (with zero-drag J2-secular fallback outside ±14 days of epoch), bundled offline TLEs, optional non-blocking CelesTrak refresh in the interactive window, and orbitable camera focus (minimum distance `10 km`). Plus 14 historic and active landing/rover pins across the Moon, Mars, Venus, and Titan (Apollo 11/15/17, Chang'e 4, Chandrayaan-3, Viking 1, Pathfinder/Sojourner, Spirit, Opportunity, Curiosity, InSight, Perseverance/Ingenuity, Venera 13, Huygens) with IAU body-fixed coordinates, date filtering, and mission fact cards.
- **High-resolution Earth and live clouds.** Optional 24K/16K NASA Blue Marble day map (tiled 24K or single 16K depending on quality setting/GPU limits), 43K NASA Black Marble 2016 night tiles, 8K clouds, anisotropic filtering, ocean specular glint, and highlight roll-off. In interactive window mode, a non-blocking refresher fetches a near-real-time `8192x4096` global satellite cloud composite when the simulated date is within ±3 days of today, falling back to the static map offline or for other dates.
- **The hop.** Turns the camera so that the straight track leaves the planet behind it (from the Moons or system view it first comes in to the planet), accelerates from rest to cruise in 10 s of ship time, cruises, brakes, and enters orbit around the target. The view includes light time (every body is where it was when its light left), aberration (exact at any speed, applied to rays), Doppler shift of blackbody colours (`T -> D * T`, Rayleigh-Jeans and Wien limits included), and unresolved bodies as flux-conserving points. A trip card shows a timeline, a map of the track, the clocks (on board, at home), the age of what you see, and a short explanation of aberration with the numbers of the current speed (shown once per trip and behind `?`). Every effect can be switched off for comparison, and `--split` shows the classic "no relativity" view next to the real one.
- **Rings, eclipses, atmospheres.** Saturn, Uranus, and Neptune rings with shadows both ways; the penumbra of every eclipse from the overlap of the solar and occulting discs; Rayleigh and Mie single scattering for Earth, Mars, Venus, and Titan; Earth's clouds and city lights.
- **What if.** A 4th-order symplectic N-body integration (Newtonian point masses plus J2) started from the real state at the chosen date: "what if Jupiter were 100 times heavier?". The altered orbit is drawn solid and the real one dashed, with a sentence saying how far a body is from where it would really be, and "Back to reality" restores everything. A card with presets (Jupiter ×100, Sun ×0.5, Io ×100) or any body and factor starts it, the view and the time step follow, and the limits (Newtonian, point masses plus J2, stops at the end of the ephemeris in 2040) are in a tooltip.
- **Video.** `--video` renders a whole hop or a JSON route (several hops in a row) deterministically through `ffmpeg`, HUD burned in, optional HDR10 (PQ, BT.2020).

---

## Checked against independent results

The physics is validated by oracles that do not share code with the thing they test (see [docs/physics/](physics/) for full write-ups and bugs caught along the way):

| What | Oracle | Result |
|---|---|---|
| Positions | JPL Horizons at random off-node times | planets < 51 m, Moon 0.6 m, Charon 9 cm |
| Light time | Horizons `VEC_CORR=LT` | Moon 0.4 m, Mars 49 m |
| Rotation | Horizons sub-observer longitude | 0.0005 deg for six planets |
| Probes | JPL Horizons at off-node times | 130 m worst (cruise), 18 m near flybys |
| Flybys | NASA mission pages (time of closest approach, altitude) | within 2 minutes; altitudes within 2 % (4 % at Neptune) |
| Eclipse | NASA Besselian elements (2026-08-12) | gamma 0.8972 vs 0.8978; umbra centre 65.3 N 25.7 W vs 65.2 N 25.2 W |
| Aberration, Doppler | explicit Lorentz transformation of the photon 4-momentum | 1e-12 |
| Moving sphere | Penrose-Terrell circle, GPU boundary pixels | 0.02 to 0.16 px |
| Doppler colour | direct Planck integration | 1.3 % |
| Hop kinematics | brute-force Simpson integration | 1e-9; arrival error 0.0003 m |
| N-body | energy, angular momentum, time reversal, analytic Kepler orbit | 1e-13, 1e-12, 12 m, 1e-9 |
| Rings, eclipses, atmosphere | CPU models in double, GPU pixel by pixel | 0.1 % to a few % |
| beta = 0 | static render | bit for bit identical |

---

## Build, Assets & Testing Details

Requirements: Linux with a Vulkan 1.3 GPU and `glslc` (shader compiler), CMake 3.22+, a C++20 compiler, `uv` (if regenerating ephemerides from source), and `ffmpeg` (for `--video`). Developed on an RTX 5080 (Arch Linux, Wayland) and verified on macOS (Apple M3 Pro via Homebrew `molten-vk` + `vulkan-loader`; run with `DYLD_FALLBACK_LIBRARY_PATH=/opt/homebrew/lib` if `libvulkan` is in Homebrew).

### 1. Compile offline

Compilation is intentionally offline and self-contained (no heavy assets are downloaded during `cmake`), keeping builds fast, reproducible, and separate from third-party asset licences:

```bash
cmake -S code -B code/build -DCMAKE_BUILD_TYPE=Release
cmake --build code/build -j
ctest --test-dir code/build -LE needs_data   # physics/core tests that do not require data/
```

### 2. Fetch runtime assets (`data/`)

Runtime assets live outside Git in `data/` (see [data/README.md](../data/README.md)):
- Base surface textures (~79 MB) + optional 24K/16K NASA Blue Marble and 43K NASA Black Marble 2016 Earth maps
- NASA SVS 8K HDR sky map (~125 MB compressed / ~556 MB uncompressed)
- JPL Horizons body ephemeris `orbit-hop.obe` (1977–2040, ~84 MB) and deep-space probe tracks `probes.obe` (~13.7 MB)

Fetch everything with one idempotent command (downloads pre-baked ephemerides and converted NASA/USGS moon maps from the pinned `v2.0.0` GitHub Release so `uv` is not required):

```bash
code/tools/fetch_data.sh
# or via the optional CMake target:
cmake --build code/build --target fetch_data
```

To regenerate the ephemerides and moon maps from upstream sources (JPL Horizons and USGS GeoTIFFs) instead, pass `OHOP_FROM_SOURCE=1` (requires `uv`):

```bash
code/tools/fetch_sky.sh                           # NASA star map, ~125 MB
code/tools/fetch_textures.sh                      # planet textures + USGS/NASA moon/Pluto maps + NASA Blue/Black Marble
uv run code/tools/bake_ephemeris.py bake          # JPL Horizons -> data/ephemeris/orbit-hop.obe
uv run code/tools/bake_ephemeris.py bake_probes   # JPL Horizons -> data/ephemeris/probes.obe
```

### 3. Full test suite & GPU selftest

Once `data/` is populated:

```bash
ctest --test-dir code/build --output-on-failure  # CPU oracles (core + core_offline) + GPU selftest
code/build/app/orbit-hop --selftest              # GPU checks, validation layers on
```

The GPU selftest (and the `gpu_selftest` CTest target) requires the Khronos validation layers (`vulkan-validation-layers` on Arch, `vulkan-validationlayers` on Homebrew); without them it stops with `requested_layers_not_present`.

Test fixtures (Horizons states) are committed; `bake_ephemeris.py fixtures`, `fixtures_lt`, and `fixtures_orient` regenerate them.

---

## CLI Examples

```bash
cd code
build/app/orbit-hop                                              # window: pick a body, drag, zoom, Travel (H)
build/app/orbit-hop --body saturn --date 2032-03-01 --shot saturn.png
build/app/orbit-hop --body earth --date "2026-08-12 17:47:05" --over 65.3,-25.7 --shot umbra.png
build/app/orbit-hop --body uranus --lat 90 --lon 0 --shot pole.png          # camera position in body's frame
build/app/orbit-hop --body jupiter --view moons --window-shot moons.png     # planet | moons | system
build/app/orbit-hop --event 6 --shot voyager2-neptune.png                   # 1..8 historic probe flybys
build/app/orbit-hop --view probes --shot probes.png                         # frame all visible probes
build/app/orbit-hop --hop earth:jupiter --at 0.5 --shot cruise.png          # a still from the hop
build/app/orbit-hop --route routes/inner-to-outer.json --video tour.mp4 [--split] [--hdr10]
build/app/orbit-hop --body earth --whatif --mass jupiter=100                # N-body what-if from the chosen date
build/app/orbit-hop --help
```

---

## Layout

| Folder | What |
|---|---|
| `code/core/` | header-only physics (Kepler, ephemeris, light time, relativity, trips, rings, eclipses, atmospheres, N-body, routes, probes, SGP4 satellites, landmarks), no Vulkan, fully tested |
| `code/gfx/`, `code/shaders/` | the Vulkan layer and scene shaders (rays, bodies, rings, atmospheres, relativity, ocean glint) |
| `code/app/` | window, session, overlays, UI (`ui.cpp`, theme, embedded Noto Sans), loaders (ephemeris, textures, live clouds, TLEs), video |
| `code/tools/` | ephemeris baking, fetch scripts, gallery renderer |
| `code/routes/` | example JSON tours |
| `docs/physics/` | physics and engineering notes (`01`–`09`) |
| `docs/img/` | gallery screenshots |
