---
title: "v3 block 6: 3D models of the spacecraft"
date: 2026-12-19
tags: [orbit-hop, rendering, spacecraft]
---

# v3 block 6: 3D models of the spacecraft

Status: implemented 2026-12-19 (task t-90707069). André picked analytic primitives over NASA glTF meshes with a raster pass (decisions.md, 2026-12-19).

## What it is
Seven craft get a model: the ISS, Hubble, Voyager 1 and 2, New Horizons, Parker Solar Probe and JWST. Each model is a few dozen primitives, ray-cast in `scene.frag` like the planets. That keeps the renderer mesh-free and the aberration exact at any speed: the shader bends the ray, not the geometry.
- **Primitives** (`core/include/ohop/craft.hpp`):
  - regular prisms (an n-gon of apothem 1, scaled; n = 4 is a box);
  - capped cylinders;
  - open paraboloid dishes (`z = x² + y²` up to the rim, a two-sided shell).
- **Schematic, not engineering models.** The overall sizes follow the published figures and `tests/test_craft.cpp` checks them; the details are illustrative.

| Craft | Parts | Sizes checked (source) |
|---|---|---|
| ISS | 26 | wingspan 109 m, truss 94 m, 73 m across a module's two wings (NASA ISS facts) |
| Hubble | 9 | 13.2 m long, 4.2 m across, arrays 2.45 x 7.56 m (NASA, ESA fact sheet) |
| Voyager 1, 2 | 10 | 3.66 m dish over a ten-sided bus, 13 m magnetometer boom (JPL) |
| New Horizons | 3 | 2.1 m dish on a triangular body (JHU APL) |
| Parker | 5 | heat shield 2.4 m across, 11.43 cm thick, white on the Sun side; about 3 m tall (NASA) |
| JWST | 30 | five sunshield layers 21.197 x 14.162 m; 18 hexagonal segments 1.32 m flat to flat; primary 6.5-6.7 m across (NASA) |

## Attitude
The app does not know each craft's real pointing timeline, so each model follows the rule its craft is flown by:

| Craft | Rule |
|---|---|
| ISS | +XVV: x along the velocity, z to nadir (LVLH). The wings track the Sun on two joints (alpha about the truss, beta about the wing), so they face it exactly. Zvezda's arrays turn about one axis. |
| Hubble | The aperture (V1) perpendicular to the Sun and as near the zenith as that allows; the Sun in the V1-V3 plane, so the arrays turning about V2 can face it. Hubble keeps more than 50° from the Sun, and its real target is unknown to the app. |
| Voyagers, New Horizons | The high-gain antenna to the Earth; roll about that line held on Canopus (ICRS RA 6h 23m 57.1s, Dec −52° 41′ 44″), the Voyagers' star-tracker reference. |
| Parker | The heat shield to the Sun. |
| JWST | The sunshield to the Sun; the telescope toward the north ecliptic pole, in its continuous viewing zone (obliquity 84381.406″). |

`attitude()` builds the body axes in the ICRF from the craft's barycentric state, the Sun and the Earth; `pose()` turns the tracked parts for the Sun's direction in the body frame.

## Light
Shader units are those of the planets: a Lambert surface of albedo a under relative irradiance E at incidence i has radiance a E cos i.
- **Sunlight.** Lambert plus a normalised Blinn-Phong lobe: `spec (m + 8)/8 cos^m(n·h)` times E cos i. The materials are schematic finishes, not measured BRDFs: white blankets, gold and silver foil, cells under cover glass (m = 2000, a glint within a few degrees of the mirror direction), the black JWST bus, the alumina-coated shield.
- **Shadows** between parts, and from a dish onto itself, by one shadow ray per pixel to the Sun.
- **The craft in a planet's shadow.** Visibility of the Sun per craft is computed on the CPU with `eclipse::sun_visibility` over every body shown (umbra 0, penumbra between).
- **Planetshine.** The brightest nearby body (largest radiance x sin²ρ) lights the diffuse part. Its mean disc radiance is `(2/3) A E Φ(f)`, with Φ(f) = `(sin f + (π − f) cos f)/π` (Lambert sphere, the law the shader already uses for unresolved points). Its geometry is the view factor from a tilted plate to a sphere (Howell's catalogue, "plane element to sphere"). The test checks that view factor against a direct integral over the sphere's disc: worst error 3.41e-12.

## In the app
- **When a model is drawn.** When its bounding sphere spans at least 1.5 px (`kCraftMinPx`). The overlay then hides the craft's diamond marker. At most two craft are drawn per frame: the one in focus first, then the largest.
- **Close-up.** *Close-up (3D model)* on the satellite and probe cards (`craft_close_up`) eases the camera to 3 framing radii, from the sunlit side:
  - three-quarters lit, a little from above;
  - satellites seen from above, so the Earth is behind them.

  The framing radius (`core`) leaves out what would make the craft small in the frame: the ISS's array poses, Voyager's magnetometer boom, the corners of JWST's sunshield.
- **Minimum distance** 1.2 framing radii. The camera can sit inside the bounding sphere, inside Voyager's boom reach for example. Rays that start inside a solid part do not hit it.
- **Exposure.** A probe in focus is metered as an albedo 0.5 surface in its own sunlight, so Voyager 1 at 173 au (on 2026-12-19, from `probes.obe` by a scratch script) is not black.
- **What if.** No models: the N-body bodies carry no craft.
- **Uniform buffer.** The craft data is a second uniform block (binding 11, `CraftBlock`: 2 craft, 64 parts), so each block stays within the 16 KiB a uniform buffer must allow (the scene block is 13,952 bytes).
- **Command line.**
  - `--craft iss|hubble|voyager1|voyager2|newhorizons|parker|jwst` selects the craft and makes the close-up.
  - `--craft-dist F` sets the distance in framing radii.
  - `--craft-view lit|side|backlit` puts the camera on the sunlit side, beside the craft, or behind it with the Sun in view.

## Oracle
- **CPU, `tests/test_craft.cpp`, 7 cases:**
  - the published sizes;
  - bounding spheres that hold every point in every pose (ISS bound 86.37 m, furthest point seen 68.89 m);
  - the attitude rules and arrays square to the Sun;
  - ray casting against a brute-force march of 30,000 steps per ray;
  - shading and the dish's self-shadow;
  - the view factor.
- **GPU, `test_craft_gpu` in the selftest.** The test takes the parameters the session hands the shader, turns off the bodies and the sky, and renders twice: part ids, then the lit image. It casts the same rays in double precision on the CPU (`craft::cast`, `craft::radiance`). Two kinds of pixel are left out:
  - pixels where five rays across the pixel disagree on the part (edges);
  - pixels where they disagree on the light by more than 2 % (shadow edges, highlights).

  Results, 8 views (two of the ISS and of JWST, one each of Hubble, Voyager 1, New Horizons at Pluto and Parker), 960x540:

| Check | Result |
|---|---|
| Wrong part ids | 0 |
| Lit pixels off by more than 3e-3 | 0, worst 1.8e-3 (Voyager), elsewhere 4.7e-4 to 9.7e-4 |
| Shift sensitivity | moving the model by 2 % of its framing radius changes 1,984 to 16,037 of the compared pixels, so a misplaced model fails |
| Attitude read back from the parameters | within 2e-8 |
| Overlay marker | hidden in every view |
| ISS in the Earth's umbra | mean radiance 1.6 % of its sunlit value (planetshine from the night side) |

## Cost
Scene pass, RTX 5080, ISS close-up over the Earth at 3840x2160, median of 15 frames:
- without the model: 1.606 ms;
- with it: 3.250 ms;
- 2.166 ms after a per-part bounding-sphere test was added (a ray whose line misses the part's sphere skips the slab and quadric work).

The test harness's shots at 960x540: the ISS 0.25 ms, JWST 0.18-0.22 ms, the probes 0.03-0.07 ms.

## Shots (`publish/gallery/*-model.jpg`, `tools/gallery.sh`)
- **ISS:** 2026-12-19 11:35 UTC over East Africa (Sun about 64° up at the sub-satellite point, from a scratch search over the bundled TLE).
- **Hubble:** 2026-12-19 12:00 UTC, over a desert coastline.
- **Voyager 1:** 2026-12-19, its dish to the Earth, the Sun behind the camera.

## Limits
- Schematic shapes and finishes. Nothing about the models is measured beyond the overall sizes above.
- Attitude rules, not timelines: Hubble's real target, the ISS's other attitudes (dockings, reboosts, ±YVV) and JWST's real pointing within its field of regard are not modelled.
- The ISS radiators are fixed. The real ones turn edge-on to the Sun.
- No light from one craft onto another; no planetshine on the specular lobe.
- At most two craft at a time, 64 parts in all.
