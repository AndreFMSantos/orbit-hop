# orbit-hop

A solar-system explorer where your camera is always in orbit around a planet or moon — and when you pick another world, you fly there at up to 99.999% of the speed of light, watching light time, aberration, and Doppler shift warp the sky as special relativity predicts. Built in C++20 and Vulkan 1.3 with real JPL Horizons positions from 1977 to 2040, deep-space probes, live ISS/Hubble tracking, and historic landing sites.

![Earth from orbit](docs/img/earth-from-orbit.jpg)

| | |
|---|---|
| ![The Moon's umbra](docs/img/eclipse-2026-08-12.jpg) | ![Saturn](docs/img/saturn-rings.jpg) |
| The total eclipse of 2026-08-12: the Moon's shadow over Greenland and Iceland, from the real ephemeris | Saturn's rings, the planet's shadow on them and theirs on the planet |
| ![Cruise at 0.9999 c](docs/img/hop-cruise.jpg) | ![Braking at Jupiter](docs/img/hop-braking.jpg) |
| Earth to Jupiter at 0.9999 c: the whole forward sky is a blue blob a few degrees wide, everything behind is invisible | Braking: the Milky Way unwraps, Jupiter appears |
| ![Voyager 2 at Neptune](docs/img/voyager2-neptune.jpg) | ![Where the probes are](docs/img/probes.jpg) |
| 25 August 1989: Voyager 2 passes over Neptune's north pole | Voyager 1, Voyager 2, and New Horizons on 7 December 2026, with the paths they took |
| ![The ISS model](docs/img/iss-model.jpg) | ![The Voyager 1 model](docs/img/voyager1-model.jpg) |
| The ISS over East Africa, its wings turned to the Sun (v3 schematic model) | Voyager 1 at 173 au, its dish turned to the Earth |

---

## Why this exists

I built `orbit-hop` right after my [black-hole simulator](https://github.com/AndreFMSantos/black-hole-sim), mostly out of curiosity: *what would it actually look and feel like to hop across the real solar system near light speed without faking the physics?*

Instead of loading triangle meshes or pre-canned animations, the scene is ray-cast analytically in a Vulkan 1.3 fragment shader using real JPL Horizons ephemerides, real planetary rotations, and exact relativistic ray transformations checked against independent math.

Then v2 grew out of the next obvious itch: if the whole solar system is already in place, where are Voyager 1 and 2, New Horizons, Parker Solar Probe, and JWST right now — and what happens if we move the entire timeline back to 1977 so you can actually jump to the flybys with the planets where they really were? From there I also added live ISS/Hubble orbits, historic landing markers on the Moon, Mars, Venus, and Titan, higher-resolution NASA Earth maps, and a "What if?" gravity sandbox where you can make Jupiter 100× heavier and watch the orbits bend away.

---

## What you can do

- **Always-in-orbit camera:** Drag to spin around any body without ever rolling the horizon. Scroll smoothly from low orbit out to `800 au`, click to select, or press `1`, `2`, and `3` for planet, moons, and solar-system views.
- **Relativistic hops (`H`):** Fly between 31 bodies (Sun, planets, Pluto, the Moon, Galilean moons, Titan, Triton, Charon, and since v3 Phobos, Deimos, six more moons of Saturn and five of Uranus) at any speed up to `0.99999 c`. The trip card tracks ship vs. home clocks, light-travel age, and a side-by-side `--split` comparison with non-relativistic flight.
- **Deep-space probes & 1977–2040 timeline:** Follow Voyager 1 and 2, New Horizons, Parker Solar Probe, and JWST with their paths since launch, jump straight to 8 historic flybys (`--event 1..8`, `--view probes`), and orbit right around any probe marker.
- **Spacecraft up close (v3):** Fly in to schematic 3D models of the ISS, Hubble, the Voyagers, New Horizons, Parker, and JWST (*Close-up (3D model)* or `--craft iss`), sized from NASA and ESA figures, turned as each craft is flown, dark in the Earth's shadow and lit by the planet below.
- **Live Earth, LEO satellites & historic landmarks:** Track the ISS and Hubble via CelesTrak TLEs and SGP4 and ride along with either (the astronaut's view: the horizon, the night side's cities, orbital sunrise), browse 14 landing and rover sites (Apollo 11/15/17, Chang'e 4, Chandrayaan-3, Viking 1, Pathfinder, Spirit, Opportunity, Curiosity, InSight, Perseverance, Venera 13, Huygens) filtered by date, and view Earth with 16K/24K NASA Blue Marble, 43K Black Marble city lights, ocean glint, and optional near-real-time 8K global clouds when within ±3 days of today.
- **Rings, eclipses & atmospheres:** Two-way ring shadows on Saturn, Uranus, and Neptune; eclipse penumbra from real disc overlap; Rayleigh and Mie scattering of every order on Earth, Mars, Venus, and Titan (Hillaire's lookup tables, checked against a Monte Carlo), with Titan's and Venus's colours fitted to their published albedos.
- **"What if?" gravity sandbox:** Run a 4th-order symplectic N-body simulation from any date with custom body masses, comparing solid altered orbits against dashed real ones.
- **HDR10 on HDR displays:** `--hdr10` or *Advanced → HDR10 output* sends the window as PQ / BT.2020 with the reference white at 203 nits, highlights eased into the display's peak, and the interface composited in linear light.
- **Video tours:** Render a hop or a multi-hop JSON route deterministically to MP4 or HDR10 via `ffmpeg`.

---

## Quickstart

Requires CMake 3.22+, git, a C/C++20 compiler, `glslc`, the Vulkan loader and a Vulkan 1.3 GPU (on Linux also the X11 and Wayland development files GLFW builds against; `ffmpeg` is optional for `--video`). The Vulkan headers come pinned with the build. `code/tools/check_deps.sh` checks all of it and prints the install command for Arch, Debian/Ubuntu, Fedora or Homebrew.

```bash
code/tools/check_deps.sh         # what is missing, and how to install it
cmake -S code -B code/build -DCMAKE_BUILD_TYPE=Release
cmake --build code/build -j
code/tools/fetch_data.sh         # fetches textures, star map, and pre-baked ephemerides into data/

cd code
build/app/orbit-hop
```

Without `data/` the app still runs (approximate orbits, flat colours, a black sky) and says in one line per missing item what it does instead and how to fetch it.

> **macOS note:** v2 was verified on Apple Silicon (M3 Pro) with Homebrew's `molten-vk` and `vulkan-loader`; v3 has not been checked on a Mac yet. If `libvulkan` is installed via Homebrew, run with `DYLD_FALLBACK_LIBRARY_PATH=/opt/homebrew/lib build/app/orbit-hop`.

A few CLI examples to jump straight to interesting views:

```bash
cd code
build/app/orbit-hop --body earth --date "2026-08-12 17:47:05" --over 65.3,-25.7 --shot umbra.png
build/app/orbit-hop --hop earth:jupiter --at 0.5 --shot cruise.png
build/app/orbit-hop --event 6 --shot voyager2-neptune.png       # Voyager 2 flyby at Neptune (1989)
build/app/orbit-hop --view probes --shot probes.png              # Frame all visible deep-space probes
build/app/orbit-hop --body earth --whatif --mass jupiter=100
build/app/orbit-hop --help
```

---

## Current status & honest limits

- **Platforms:** Developed on Linux (RTX 5080, Arch Linux / Wayland, Vulkan 1.3) and, up to v2, verified on macOS (Apple M3 Pro via MoltenVK); v3 is tested on Linux only (an RTX 5080, and Mesa's lavapipe in CI). Mouse and keyboard logic is covered by unit tests rather than automated input in a live compositor.
- **Honest limits:**
  - Rings are procedural bands on published boundaries with representative optical depths.
  - Venus and Titan haze are artistic approximations.
  - The N-body "what if" mode is Newtonian (point masses + J2), with no relativity and no asteroids.
  - Sky colours under Doppler shift use a per-pixel colour-temperature approximation.
  - Moon libration beyond the IAU series is not modelled.
  - The spacecraft models are schematic (published overall sizes, illustrative details) and follow attitude rules, not each craft's real pointing history.
  - The ephemeris covers `1977–2040`; dates outside are clamped. Within 30 days of a flyby, probes are placed relative to the planet because published probe trajectories and modern planet ephemerides disagree (by about 14,000 km at Neptune).
  - The interactive window optionally refreshes live Earth clouds and CelesTrak TLEs in the background; everything works fully offline with static maps and bundled fallback TLEs.

---

## Digging deeper

- [docs/technical-overview.md](docs/technical-overview.md) — full feature breakdown, independent oracle validation table, regenerating `data/` from JPL Horizons (`OHOP_FROM_SOURCE=1`), full CLI options, and repository layout
- [docs/physics/](docs/physics/) — physics and engineering notes written along the way (`01` through `13`)
- [data/README.md](data/README.md) — runtime asset breakdown and storage notes
- [CREDITS.md](CREDITS.md) — third-party texture, star map, data, and font attributions

## Licence

MIT (see [LICENSE](LICENSE)). Third-party code and data keep their own licences and are fetched, not redistributed: see [CREDITS.md](CREDITS.md).
