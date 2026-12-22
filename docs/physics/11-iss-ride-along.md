---
title: "v3 block 4: riding along with the ISS"
date: 2026-12-19
tags: [orbit-hop, camera, satellites]
---

# v3 block 4: riding along with the ISS

Status: implemented 2026-12-19 (task t-7b753937).

## What it is
The camera sits at the satellite's SGP4 position (ISS or Hubble), in the frame the session already built for a focused satellite: x radial, y along-track (`h × r`), z the orbit normal. That is the LVLH (local vertical, local horizontal) frame up to the order and signs of its axes.
- **Default look:** ahead along the track (y), up = the zenith (x), pitched down by the horizon's dip plus a quarter of the vertical field, so the horizon sits a quarter of the view below the top edge.
- **Free look:** `orbitcam::apply_free_look` yaws about the zenith, then pitches about the camera's right axis, so the right axis stays horizontal and the horizon never rolls. F returns to the default look.
- **In the window:**
  - Drag with either button to look around. The wheel does nothing: there is no distance to change.
  - A click on the Earth below is a look-around gesture and leaves the satellite card (with *Leave*) open.
  - Any new selection (another body, satellite, probe, a view key) ends the ride.
- **Overlay:** the ridden satellite's marker and orbit ring are not drawn, because the marker is the eye and the ring passes through it.
- **Command line:** `--ride iss|hubble`, `--yaw DEG`, `--pitch DEG` (pitch 0 = the local horizontal).

## Oracle
From a height h above a sphere of radius R the horizon lies `dip = acos(R / (R + h))` below the horizontal. With the camera level and a ray `fwd + a right + b up` (the shader's pinhole, `a = ndc_x tan(fov/2) aspect`, `b = ndc_y tan(fov/2)`), the horizon is where `b = −tan(dip) √(1 + a²)`. The selftest renders the ISS at a sunlit moment, facing the Sun's azimuth (so the horizon ahead is lit), with no atmosphere and no sky. It finds the first ground row in three columns and requires:
- each row within 1 px of the expected one;
- the two side columns equal, which a rolled camera would not give;
- the eye within 1 m of the ISS;
- the wheel ignored;
- a new selection ending the ride.

Measured: 415.0 km, dip 20.142°, rows 605 / 589 / 605 against 605.0 / 588.7 / 605.0 (worst 0.30 px). One pixel of the horizon is about 3.5 km of height here, so the test would see a camera misplaced by more than that.

## Shots (`publish/gallery/iss-*.jpg`, bundled TLE of 2026-12-09)
- **Day:** 2026-12-19 00:40 UTC over the Pacific (Sun 57° up).
- **Night:** 03:14 UTC over the Mediterranean heading north-east; Italy, Sicily and Sardinia lit.
- **Sunrise:** 04:53:50 UTC over Central Europe, yaw −29.4°, pitch −17°: the layered limb ten seconds before the Sun clears it.

Times found with a scratch search over one day of the TLE (shadow cylinder, sub-point from the IAU Earth orientation).
