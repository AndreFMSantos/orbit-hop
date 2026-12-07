# Orbit lines that wobble, and what-if lines that vanish (2026-11-29)

Owner report: in the solar-system view the orbit lines (solid = scenario, dashed = reference) shake from frame to frame, Pluto's most, also in the normal view; and with an experiment running they are missing at some zooms.

## 1. The wobble: measurement and cause

The line was the osculating ellipse of the instantaneous heliocentric state, recomputed every frame (`ring_about` in `overlay.hpp`). Measured on the baked ephemeris (Sun-centred frame, system view at 1440p = 22.5 px/au), ellipse of a planet at t against the same planet half a day later (the Hausdorff distance between the two conics):

| body | heliocentric osculating (before) | smoothed (now) |
|---|---|---|
| Pluto | **9.6 px per half day** (frame to frame at 1 month/s) | 0.006 px |
| Neptune | 0.22 px | 0.004 px |
| Uranus | 0.05 px | 0.04 px (its small moons are not in the catalogue) |
| Saturn, Jupiter, Earth, inner planets | <= 0.07 px | <= 0.005 px |

Over the whole span 2020-2040 (slow drift, real physics: Neptune and Uranus perturbing each other, Jupiter and Saturn perturbing everything): Pluto 39 px before, 12 px now; Neptune 12.3 before, 10.2 now; Uranus 6.5 before, 4.4 now. Those are smooth changes over years (minutes at 1 month/s), not shaking.

Two causes, both errors in the **velocity** that goes into the osculating elements (delta a / a = 2 delta v / v):

1. **The body is not the centre of mass of its system.** The ephemeris gives Pluto's centre, which circles the Pluto-Charon barycentre (2035 km out, 6.39 d, 23 m/s). On Pluto's 5.4 km/s that is 0.43 %, so the osculating a jumps by +-0.34 au; at 1 month/s (0.5 d per frame) the line flickers. Verified in the data: osculating a of Pluto sampled every 6 months zig-zags 38.97 to 40.25 au, the signature of the 6.39 d aliasing. Same mechanism, smaller: Neptune/Triton, Earth/Moon, Saturn/Titan, Jupiter/Galilean moons.
2. **The Sun is not at rest.** Heliocentric elements carry the Sun's reflex motion about the barycentre (Jupiter: 12.5 m/s, 11.9 yr), 0.2 % of Neptune's speed: Neptune's line moved 10 px over the 20 years, Uranus's 6.8, Saturn's 2.4.

## 2. The fix (`core/include/ohop/orbit_conic.hpp`)

The planet's line is the ellipse of the **barycentre of its own system** (planet and catalogue moons) about the **barycentre of everything nearer to the Sun** (Sun and inner planets with their moons: Jacobi coordinates), with the sum of the two masses. The body is that barycentre plus the small vector `shift` (2035 km for Pluto, 4670 km for the Earth), which is added to every point of the line. So:

- the line still passes **exactly** through the body at this instant, at any zoom (1 m in the core test, 0.05 px in the overlay test at 12 Earth radii with the Earth selected): the guarantee for the selected body is kept, and so is the body-on-its-line property of every other planet, so there was no need for a "smoothed far, exact near" split;
- `shift` turns with the moons, not with the orbit: 1e-4 px at the system view;
- the focus of the drawn ellipse is the interior barycentre, not the Sun: at most 0.005 au off (Jupiter's pull on the Sun), 0.1 px at the system view. In a what-if with Jupiter x100 the Sun-Jupiter barycentre is 0.5 au off the Sun and Saturn's line is centred there: that is where Saturn really orbits;
- what-if: the solid line uses the N-body states with the scaled masses, the dashed one the reference states with the real masses, hung on the same (N-body) focus; the hollow marker is `focus + body_rel()` of the reference conic, on the dashed line by construction. A planet the scenario has left on no bound orbit has no solid line, but its dashed one is still drawn (a first version dropped it);
- moons about their planet keep the exact osculating conic (the Moon's own osculating ellipse does change every month, evection: that is the real orbit, and it is only shown in the Moons view).

Tests: `core/tests/test_orbit_conic.cpp` (frame-to-frame bound 0.1 px for all nine planets, the old construction must exceed 5 px, i.e. the test has teeth; passes through the body to 1 m; Pluto's offset 2035 km), selftest "planet lines do not wobble" (overlay level, 2560x1440, normal and what-if dashed; the old code gives 16.4 px), "orbit lines" (the independent-conic oracle now uses the smoothed conic). Mutation checks: dropping the moons from the system re-creates 9.6 px for Pluto in the core test; `planet = false` in the overlay fails the overlay test with 16.4 px.

## 3. Lines missing at some zooms with an experiment running

Diagnosed with the fade values per distance, then a count of drawn lines over 1-150 au for six experiments. With **Jupiter x100** the Galilean moons are flung out; the Moons view of Jupiter is fitted around every moon (a flung-out moon contributed its position instead of an orbit), so its distance became 2.2e13 m, **further than the system view (9.6e12 m)**. The line fade and the view classification assume Planet < Moons < System; with the order swapped the planets' lines only faded in from about 100 au (and the camera was classified "Moons view" at the system distance). Selecting Jupiter during that experiment gave 0 solid and 4 dashed lines between 5 and 40 au instead of 9 and 9.

Fix in `Session::view_distance`: unbound moons are left out of the Moons fit, and the Moons distance is clamped between twice the Planet distance and a quarter of the System distance, so the order always holds. The normal fade itself had no gap (Earth: Moons set 1.00 up to 0.5 au, System set 1.00 from 1 au, 0.56 / 0.44 at 0.7 au). Test "what-if lines at every zoom": 6 experiments x 24 zooms from 1 to 150 au, drawn lines against an independent count of the conics that have a point in the window (87 samples with the focus on the Sun), view order, mutation-checked (without the fix: 0 solid of 9 expected at 5.7 au).

## 4. Overlay cache

`OverlayKey` already includes the experiment id, restarts, masses, the epoch (tolerance below one frame at 1 month/s) and the camera; the existing cache test covers mass changes, restarts and on/off. Nothing needed.
