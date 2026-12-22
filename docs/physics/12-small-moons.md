---
title: "v3 block 5: thirteen small moons"
date: 2026-12-19
tags: [orbit-hop, ephemeris, orientation, textures, nbody]
---

# v3 block 5: thirteen small moons

Status: implemented 2026-12-19 (task t-491c3b80). Scope chosen by André: Phobos and Deimos (triaxial), Mimas, Enceladus, Tethys, Dione, Rhea, Iapetus, Miranda, Ariel, Umbriel, Titania, Oberon. The catalogue grows from 18 to 31 bodies.

## Positions: `data/ephemeris/moons.obe`
A second OBE1 file (90.3 MB, 16 series, 2,102,996 Horizons rows), so that the planets' file stays as it is. Every series is relative to the barycentre of its planet's system (Horizons `500@4`, `500@6`, `500@7`):
- `mars_c`, `saturn_c`, `uranus_c`: the planet's centre;
- the moons.

The app draws a moon at `planet (orbit-hop.obe) + moon − <planet>_c`.

Why not relative to the planet's centre: the centre wobbles with the other moons. Titan moves Saturn by ~290 km over 16 days; Titania moves Uranus by ~17 km over 8.7 days. That motion is fast compared with an outer moon's orbit, and a low-degree polynomial cannot follow it: Oberon relative to Uranus' centre was 27 km off between the nodes.

Why not chain to the barycentre's own position (moon rel `7`, `7` rel SSB): Horizons' satellite solutions use a system barycentre that is not DE441's.

| Date | `(799 rel SSB − 7 rel SSB) − 799 rel 7` |
|---|---|
| 2009-06-17 | 494.8 km |
| 2026-12-19 | 1236.3 km |

Differences taken inside one satellite solution agree to the last digit: `(704 rel 7 − 799 rel 7) − 704 rel 799` = 0.0000 km at both dates. These are Horizons geometric vectors of 704 (Oberon), 799 (Uranus) and 7 (the Uranus barycentre) at centres `500@0`, `500@7` and `500@799`.

Segments come from a measured scan (each moon fitted at several segment lengths and degrees, the error read between the nodes) and are set per moon in `MOONS` in the bake script:
- at most one orbit per segment;
- 9 or 13 samples and 12 to 20 coefficients;
- the planet-centre series use 2-day segments (16 days for Mars).

**Oracle.** Horizons states at off-node times, 1977-2040 (`core/tests/fixtures/horizons_moons.json`), compared as moon minus planet, the way the app draws them. The test limits are 1 km and 0.25 m/s.

| Moon | Position | Velocity |
|---|---|---|
| Phobos | 9.6 m | 1.4 cm/s |
| Deimos | 58 m | 1.3 cm/s |
| Mimas | 173 m | 5.2 cm/s |
| Enceladus | 5.8 m | 0.24 cm/s |
| Tethys | 12.8 m | 0.10 cm/s |
| Dione | 9.1 m | 0.14 cm/s |
| Rhea | 23.9 m | 0.36 cm/s |
| Iapetus | 31.3 m | 0.08 cm/s |
| Miranda | 8.5 m | 0.19 cm/s |
| Ariel | 15.0 m | 0.78 cm/s |
| Umbriel | 2.6 m | 0.09 cm/s |
| Titania | 11.9 m | 0.14 cm/s |
| Oberon | 23.6 m | 0.24 cm/s |

Mimas is the worst. It has the most eccentric orbit of these moons and is already fitted with 13 samples and 20 coefficients per segment.

Without the file, or outside 1977-2040, the small moons do not exist (`bodies::exists()`). `Session::shown()` keeps them out of:
- the scene and the shadows;
- the labels and the orbit lines;
- the body lists, the camera's keep-out and the trip planner.

If the date leaves their span while one is in focus, the view moves to its planet and says why.

## Rotation
All 13 moons use the pck00011 elements with every nutation/precession term: the Mars (M1-M26), Saturn (S1-S8) and Uranus (U1-U18) angles. The tables are generated from the kernel by script.

**Oracle.** The Horizons sub-observer point from Earth:
- **Longitude:** worst 2.4e-5 deg.
- **Latitude:** Horizons reports it on an oblate spheroid with the moon's longest axis a as equatorial radius and its polar axis c. That spheroid fits Mimas to 0.14 deg; the full triaxial ellipsoid misses by 2 deg (measured 2026-12-19). The test allows 0.25 deg.
- **Phobos and Deimos:** the latitude implied by Horizons changes from sample to sample. Deimos's (c/a)² ranges from 0.27 to 0.41, so Horizons follows a shape model that no ellipsoid reproduces. Their pole is checked through the longitude and the sign of the latitude only.

## Shapes: Phobos and Deimos as ellipsoids
The semi-axes are pck00011's: Phobos 13.0 × 11.4 × 9.1 km, Deimos 7.8 × 6.0 × 5.1 km. The catalogue radius is the volume-equivalent one (a test checks `cbrt(abc)`).

`scene.frag` intersects the ellipsoid in the body frame:
1. Start at the ray's closest approach to the centre, a vector of metres. Float precision holds there, where the camera's distance would not.
2. Scale by the semi-axes and solve on the unit sphere.
3. Take the normal from the quadric's gradient: lighting and shadows use the true surface point and normal, and the map is looked up by the planetocentric direction of that point.

The bounding sphere (the long semi-axis) is used for culling and the camera's keep-out.

**Oracle.** `test_ellipsoid_gpu` takes Phobos through the real session-to-shader path from three directions. It compares each pixel with a double-precision CPU ray cast using the same rotation, unlit (silhouette) and lit (Lambert with the gradient normal). Results:
- 0 wrong pixels outside the 4e-3 limb band, in all three views;
- shading off by at most 9.5e-4 of full;
- between 27,305 and 40,926 compared pixels in each view would be wrong with the mean-radius sphere, so a shader that ignored the shape fails.

## Surface maps
Seven USGS mosaics, converted by `tools/make_textures.py` like the v2 maps (sources, SHA-256 and credits in `tools/fetch_textures.sh` and `data/textures/CREDITS.md`):
- Phobos: Viking, Stooke, DLR control network;
- Mimas: Cassini, 8 pixels/degree;
- Enceladus 110 m, Tethys 293 m, Dione 154 m, Rhea 417 m, Iapetus 783 m.

**Longitude convention.** The ISIS labels of the Enceladus, Rhea and Iapetus files say "PositiveWest", but the data are east-positive. This was checked against USGS Gazetteer features.

**Oracle.** In `core/tests/test_textures.cpp`, each map has two or three features at their Gazetteer positions, with a brightness check (Bright or Dark) or a detail check (Detailed or Smooth: the disc's high-frequency content against the whole map's):
- Stickney and Limtoc on Phobos;
- Herschel on Mimas;
- the south polar terrain on Enceladus;
- Odysseus and Penelope on Tethys;
- Padua Chasmata on Dione;
- Inktomi on Rhea;
- Cassini Regio and Engelier on Iapetus.

The thresholds lie between the correct map and its mutations. The checks must fail on the map mirrored east-west, shifted by 180 deg and flipped north-south, and they do for all seven.

**Not drawn.**
- Deimos has no map: the only global one in the USGS storage states neither source nor terms.
- Uranus' moons have no map: Voyager 2 saw only their southern halves, and there is no global mosaic.
- These six bodies have a flat albedo.
- The Saturnian maps are brightness-normalised. Iapetus' dark leading side shows only at about 0.44 of the map's mean, where the real contrast is ten to one or more.

## Shadows
Saturn now has seven moons, one more than the shader's six occluder slots. The scene builder therefore keeps only bodies whose umbra or penumbra can reach the target:
- on its sunward side;
- closer to the line through it towards the Sun than the two radii plus the penumbra's growth over the gap.

These are ranked by that ratio. Usually zero to two pass.

## What if: 31 bodies
- **Cost.** One 60 Hz frame at 1 month/s is 1461 Yoshida steps of 30 s. With all 465 pairs it took 6.55 ms (2.62 ms with the 18 v2 bodies), so a 0.1 s frame (39 ms) tripped the 12 ms slow-down. Leaving out the attraction between moons of different planets removes 172 pairs and brings the frame to 4.35 ms (2.00 ms for the v2 set). The largest such pull is Ganymede's on the Moon, about 2e-11 m/s², and its effect relative to the Earth is a thousand times smaller. Whole pair terms are left out of `energy()` too, so the Hamiltonian is still exact: 31 bodies over 10 days drift by 2.1e-15 in energy. The one-year divergence from DE441 barely moves (the Moon 60.0 km, Io 715 km). Measured with a scratch harness on omarchy.
- **Bodies that fall in.** A moon that keeps its real speed around a planet made much heavier falls almost straight in. As point masses, Phobos around Mars ×100 would pass 47 km from the centre at about 430 km/s. No 30 s step resolves that, so it was flung out of the solar system: 70 au within the run.

  Now a body that comes closer to one of its ancestors than the two radii merges into it, with mass, momentum and centre of mass conserved (momentum change 4.3e-14). It then rides on that body and leaves the run, and the window says so, for example "Phobos and Deimos fell into Mars".

  Measured, from 2026-12-19:

  | Experiment | Result |
  |---|---|
  | Jupiter ×100 (a preset) | Io, Europa, Ganymede and Callisto merge within 7.1 h. In v2 they were flung out silently. |
  | Jupiter ×5 | Io merges. |
  | Earth ×100 | The Moon merges. |
  | Charon ×100 | Charon merges into Pluto. |
  | Io ×100, Sun ×0.5 | Nothing merges. |

## Not done / limits
- The albedos of the 13 moons are the Wikipedia infobox values, not checked against the papers.
- Iapetus has no two-tone look (see Surface maps).
- Deimos and the Uranian moons are untextured.
- Phobos' and Deimos' lumpy shapes are not modelled: an ellipsoid only.
- Their shadows on Mars use the mean radius.
