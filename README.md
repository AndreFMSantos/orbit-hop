# orbit-hop

A solar-system explorer whose camera is always in orbit around a body, and which **hops** from world to world at a speed you choose up to 0.99999 c, with the real special-relativistic view on the way: light time, aberration and Doppler shift, checked against independent results. Real positions from JPL Horizons (2020 to 2040), real rotation, Saturn's rings, the shadow of the Moon on Earth during the eclipse of 12 August 2026, atmospheres, an N-body "what if" mode. C++20 and Vulkan 1.3.

![Earth from orbit](docs/img/earth-from-orbit.jpg)

| | |
|---|---|
| ![The Moon's umbra](docs/img/eclipse-2026-08-12.jpg) | ![Saturn](docs/img/saturn-rings.jpg) |
| The total eclipse of 2026-08-12: the Moon's shadow over Greenland and Iceland, from the real ephemeris | Saturn's rings, the planet's shadow on them and theirs on the planet |
| ![Cruise at 0.9999 c](docs/img/hop-cruise.jpg) | ![Braking at Jupiter](docs/img/hop-braking.jpg) |
| Earth to Jupiter at 0.9999 c: the whole forward sky is a blue blob a few degrees wide, everything behind is invisible | Braking: the Milky Way unwraps, Jupiter appears |

## What it does

- **Always in orbit, never rolled.** Pick a body; the camera circles it (one turn in 4 minutes by default, the same at every zoom; a real Keplerian orbit is an option). The camera is a latitude and a longitude about the body's pole, so no gesture can tilt the horizon. Left drag turns the planet like a globe, right drag looks around, the wheel zooms smoothly from a planet to the whole solar system, a click selects, and three buttons (keys `1 2 3`) frame the planet, the planet with its moons, or the solar system. Bodies too small to see become labelled markers; orbit lines are the real osculating conics and pass through the body.
- **Sunlit objects are metered, the sky is not.** In the window an automatic exposure scales only reflected light, rings and atmospheres (like a camera metering the planet in focus); the sky never changes. When the Sun itself is in focus in the window, a metered solar filter reveals `8k_sun.jpg` with limb darkening instead of clipping to white. Command-line renders stay physical unless `--auto-exposure`.
- **Real positions.** 18 bodies (Sun, planets, Pluto, the Moon, the Galilean moons, Titan, Triton, Charon) from JPL Horizons, Chebyshev-fitted (planets within 51 m of Horizons, the Moon within 0.6 m), IAU rotation of each body, texture maps for all 18 (planets: Solar System Scope, CC BY 4.0; Pluto, Charon, Io, Europa, Ganymede, Callisto, Titan, Triton: NASA/USGS Astrogeology mosaics, public domain; credits below).
- **The hop.** Turns the camera so that the straight track leaves the planet behind it (from the Moons or system view it first comes in to the planet), accelerates from rest to cruise in 10 s of ship time, cruises, brakes, and enters orbit around the target. The view includes the light time (every body is where it was when its light left), aberration (exact at any speed, applied to rays), the Doppler shift of blackbody colours (T to D T, the Rayleigh-Jeans and Wien limits included) and the unresolved bodies as flux-conserving points. A trip card with a timeline, a map of the track, the clocks (on board, at home), the age of what you see, and a short explanation of aberration with the numbers of the current speed, shown once per trip and behind a "?". Every effect can be switched off for comparison, and `--split` shows the classic "no relativity" view next to the real one.
- **Rings, eclipses, atmospheres.** Saturn, Uranus and Neptune rings with shadows both ways; the penumbra of every eclipse from the overlap of the solar and occulting discs; Rayleigh and Mie single scattering for Earth, Mars, Venus and Titan; Earth's clouds and city lights.
- **What if.** A 4th-order symplectic N-body integration (Newtonian point masses plus J2) started from the real state at the chosen date: "what if Jupiter were 100 times heavier?". The altered orbit is drawn solid and the real one dashed, with a sentence saying how far a body is from where it would really be, and "Back to reality" restores everything. A card with presets (Jupiter x100, Sun x0.5, Io x100) or any body and factor starts it, the view and the time step follow, and the limits (Newtonian, point masses plus J2, stops at the end of the ephemeris in 2040) are in a tooltip.
- **Video.** `--video` renders a whole hop or a JSON route (several hops in a row) deterministically through ffmpeg, HUD burned in, optional HDR10 (PQ, BT.2020).

## Checked against independent results

The physics is validated by oracles that do not share code with the thing they test; the notes in [docs/physics](docs/physics) list every number and the bugs it found (a mirrored camera, Horizons' own inconsistency for Uranus and Neptune, float cancellation in three places; `07` covers the camera, views, orbit lines and exposure).

| What | Oracle | Result |
|---|---|---|
| Positions | JPL Horizons at random off-node times | planets < 51 m, Moon 0.6 m, Charon 9 cm |
| Light time | Horizons `VEC_CORR=LT` | Moon 0.4 m, Mars 49 m |
| Rotation | Horizons sub-observer longitude | 0.0005 deg for six planets |
| Eclipse | NASA Besselian elements (2026-08-12) | gamma 0.8972 vs 0.8978; umbra centre 65.3 N 25.7 W vs 65.2 N 25.2 W |
| Aberration, Doppler | explicit Lorentz transformation of the photon 4-momentum | 1e-12 |
| Moving sphere | Penrose-Terrell circle, GPU boundary pixels | 0.02 to 0.16 px |
| Doppler colour | direct Planck integration | 1.3 % |
| Hop kinematics | brute-force Simpson integration | 1e-9; arrival error 0.0003 m |
| N-body | energy, angular momentum, time reversal, analytic Kepler orbit | 1e-13, 1e-12, 12 m, 1e-9 |
| Rings, eclipses, atmosphere | CPU models in double, GPU pixel by pixel | 0.1 % to a few % |
| beta = 0 | static render | bit for bit identical |

## Build

Linux with a Vulkan 1.3 GPU and `glslc` (shader compiler), CMake 3.22+, a C++20 compiler, `uv` (to bake the ephemeris), `ffmpeg` (videos). Developed on an RTX 5080 (Arch Linux, Wayland) and verified on macOS (Apple M3 Pro via Homebrew `molten-vk` + `vulkan-loader`; run with `DYLD_FALLBACK_LIBRARY_PATH=/opt/homebrew/lib` if `libvulkan` is in Homebrew). The window's mouse and keyboard handling is covered by unit tests of the logic, not by automated input in a live compositor.

### 1. Compile

Compilation is intentionally offline and self-contained (no heavy assets are downloaded during `cmake`), keeping builds fast, reproducible, and separate from third-party asset licences:

```bash
cmake -S code -B code/build -DCMAKE_BUILD_TYPE=Release
cmake --build code/build -j
ctest --test-dir code/build -LE needs_data   # physics/core tests that do not require data/
```

### 2. Fetch runtime assets (`data/`)

Runtime assets (all 18 surface textures ~79 MB, NASA SVS 8k HDR sky map ~125 MB compressed / ~556 MB uncompressed, and JPL Horizons ephemeris `orbit-hop.obe` ~26.7 MB) live outside Git in `data/`. Fetch everything with one command (idempotent, downloads the pre-baked ephemeris and converted NASA/USGS moon maps from GitHub Releases so `uv` is not required):

```bash
code/tools/fetch_data.sh
# or via the optional CMake target:
cmake --build code/build --target fetch_data
```

To regenerate the ephemeris and moon maps from upstream sources (JPL Horizons and USGS GeoTIFFs) instead, pass `OHOP_FROM_SOURCE=1` (requires `uv`):

```bash
code/tools/fetch_sky.sh                         # NASA star map, ~125 MB
code/tools/fetch_textures.sh                    # planet textures (CC BY 4.0) and USGS/NASA moon/Pluto maps (public domain), see CREDITS.md
uv run code/tools/bake_ephemeris.py bake        # JPL Horizons -> data/ephemeris/orbit-hop.obe (a few minutes, polite requests)
```

Once `data/` is populated, run the full test suite and GPU selftest:

```bash
ctest --test-dir code/build --output-on-failure  # CPU oracles (core + core_offline) + GPU selftest
code/build/app/orbit-hop --selftest              # GPU checks, validation layers on
```

The GPU selftest (also the `gpu_selftest` ctest target) needs the Khronos validation layers (`vulkan-validation-layers` on Arch, `vulkan-validationlayers` on Homebrew); without them it stops with `requested_layers_not_present`.

The test fixtures (Horizons states) are committed; `bake_ephemeris.py fixtures`, `fixtures_lt` and `fixtures_orient` regenerate them.

## Run

```bash
cd code
build/app/orbit-hop                                              # window: pick a body, drag, zoom, Travel (H)
build/app/orbit-hop --body saturn --date 2032-03-01 --shot saturn.png
build/app/orbit-hop --body earth --date "2026-08-12 17:47:05" --over 65.3,-25.7 --shot umbra.png
build/app/orbit-hop --body uranus --lat 90 --lon 0 --shot pole.png          # a camera position in the body's frame
build/app/orbit-hop --body jupiter --view moons --window-shot moons.png     # planet | moons | system
build/app/orbit-hop --hop earth:jupiter --at 0.5 --shot cruise.png          # a still from the hop
build/app/orbit-hop --route routes/inner-to-outer.json --video tour.mp4 [--split] [--hdr10]
build/app/orbit-hop --body earth --whatif --mass jupiter=100                # N-body what-if from the chosen date
build/app/orbit-hop --help
```

## Layout

| Folder | What |
|---|---|
| `code/core/` | header-only physics (Kepler, ephemeris, light time, relativity, trips, rings, eclipses, atmospheres, N-body, routes), no Vulkan, fully tested |
| `code/gfx/`, `code/shaders/` | the Vulkan layer and the scene shader (rays, bodies, rings, atmospheres, relativity) |
| `code/app/` | window, session, overlays, the UI (`ui.cpp`, theme, embedded Noto Sans), video |
| `code/tools/` | ephemeris baking, fetch scripts, the gallery renderer |
| `code/routes/` | example JSON tours |
| `docs/physics/` | the physics notes written along the way |

## Honest limits

Rings are procedural bands on the published boundaries (the optical depths are representative); Venus and Titan haze are artistic; the N-body mode has no relativity and no asteroids; the sky colours under Doppler use a per-pixel colour temperature (an approximation); the Moon's libration beyond the IAU series is not modelled. The ephemeris covers 2020 to 2040; dates outside are clamped.

## Licence

MIT (see [LICENSE](LICENSE)). Third-party code and data keep their own licences and are fetched, not redistributed: see [CREDITS.md](CREDITS.md).
