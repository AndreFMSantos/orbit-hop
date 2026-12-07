# P4: the journey at c

Status: done on omarchy, 2026-11-23. Decision point 2 (does the hop *feel* right, default beta) needs André at the screen.

## What the observer sees, and how it is computed
- **Rest frame** = solar-system barycentric ICRF frame. The observer moves on a straight line at beta(t); in orbit mode the orbital speed (< 1e-4 c) is neglected.
- **Light time.** Every body is placed where it was when the light that reaches the camera left it: `lighttime::retarded` per body per frame (fixed point, 1e-12 s). Sunlight on a body uses the Sun's position retarded *from that body's emission event*. Rigid-body approximation (planets move at 1e-4 c); `--no-lighttime` switches it off.
- **Aberration.** Pixel ray (observer frame) -> rest-frame ray by `tan(theta/2) = e^{eta} tan(theta'/2)` (`relativity.hpp`, mirrored in `scene.frag`). Exact at any speed and FOV, no meshes to distort; precision kept at gamma ~ 500 by working with tan(theta/2) (the front/back hemisphere forms differ, see below) and `1 - beta = 2/(e^{2 eta}+1)` from the rapidity.
- **Doppler.** D = 1 / (gamma (1 - beta cos theta')). A blackbody at T becomes one at D T with no extra amplitude (I_nu/nu^3 invariant, tested). A 257 x 65 table of log10 channel ratios `rgb_abs(D T0)/rgb_abs(T0)` (Planck integrated against the Wyman et al. CIE fit) gives per-channel radiance for D in [1e-3, 1e3]: bolometric D^4, the Rayleigh-Jeans slope (~D) when blueshifted far above the visible, the Wien collapse when redshifted.
  - Planets and the Sun: T0 = 5772 K (reflected sunlight keeps the solar spectrum shape). The Sun is a self-luminous disc, radiance sigma T^4 / 1361 W m^-2 = 4.62e4 in units where a Lambert planet is albedo x E_rel x cos.
  - The sky map: each pixel gets a colour temperature from its R/B ratio. **Approximation**: a real star field is a mixture of spectra. Labelled in the UI as approximate (to do: Hipparcos colour indices).
- **Unresolved bodies** (< 0.75 px observed radius) are flux-conserving Gaussians: radiance x pi alpha^2 / D^2 (solid angle transforms as D^-2).
- Sky texture LOD follows the aberrated pixel footprint (rest-frame angle = pixel x D).

## The hop (`trip.hpp`, `Session`)
- Rapidity profile in SHIP time (revised after review): smootherstep ramps of 10 s of ship time from rest to cruise and back ("0 to c in 10 s"; they shrink for hops too short to fit them), cruise at beta_max (default 0.9999, 0.5-0.99999). Rest-frame time t(tau) = int cosh(eta) dtau and distance x(tau) = c int sinh(eta) dtau by Gauss-Legendre (tests: brute-force Simpson, 2e6 points, 1e-9). This is kinematics, not a rocket equation (the ramp is ~3e6 g).
- Camera director: the view starts as the orbit view, keeps looking at the origin while the ship leaves (the planet recedes, redshifts and dims), swings to look ahead at the destination during the cruise, and unwraps as the ship decelerates; there are no departure or arrival rings; the image "up" is carried along without roll (no-roll transport of the departure up, the remainder absorbed by the arrival settle). Playback runs ship time at max(1, ship duration / playback seconds) x real time.
- In orbit mode the time rate is the user's choice (steps 1x, 1 min/s, 1 h/s, 1 day/s, 1 week/s, 1 month/s, starting at 1x) and the camera orbit is independent of it: a steady turn of one turn in 4 minutes by default, or a real Keplerian orbit as an option. Nothing about the camera depends on the time rate or on zoom.
- Intercept: the arrival point is on the camera's future orbit around the target, facing the origin if the straight track clears the target; T from bisection on `x(T) = |target(T) + offset - start|`.
- States: orbit -> align (the camera turns about the body along a great circle, by the smallest angle that leaves the body behind the track; from the Moons or system view it first comes in to the planet view, with the mode still Orbit and a "moving into position" card) -> accelerate -> cruise -> decelerate -> arrive, the view easing from "looking ahead" to "looking at the planet".
- Time compression scales playback only: `trip_rate = T / hop_seconds`; the observer is a pure function of rest-frame time.
- Earth -> Jupiter, 2026-11-23: 5.15 au, rest frame 2575 s (42.9 min) at beta = 0.9999, ship time 50.3 s (2 x 10 s ramps + 30 s cruise), Doppler straight ahead 141 (5772 K -> 8.2e5 K).
- HUD: rest-frame and ship time, beta, gamma, 1 - beta, Doppler ahead, distance, "what you see of the destination is N min old", the light-only time, playback left; rear view; per-effect toggles; abort (returns to the origin's orbit).

## Oracles
| Check | Result |
|---|---|
| Aberration + Doppler vs explicit Lorentz transformation of the photon 4-momentum (CPU) | 2000 random cases, beta up to 0.999: direction 1e-12, D 1e-11 |
| Exact inverses, gamma up to 548; small-angle scaling e^{-eta} | 1e-12; 1e-6 |
| Solid angle transforms as 1/D^2 (numerical Jacobian) | 1e-5 |
| Penrose-Terrell circle, CPU (3 speeds) / GPU raster boundary pixels (beta 0.5, 0.9, 0.99) | 1e-12 / 0.16, 0.07, 0.02 px |
| GPU aberrated sky vs CPU double (4 views incl. along/against the motion) | worst diff/tolerance 0.60 |
| GPU Doppler colour vs Planck integration (9 cases, D from 0.5 to 83) | worst 1.33 % |
| beta = 0 with all effects on vs static render | 0 of 921600 HDR values differ (bit for bit) |
| Point source flux, beta 0, 0.6, 0.95 | 0.3 %, 0.4 %, 0.4 % |
| Proper time / distance vs brute-force integration, beta up to 0.99999 | 1e-9 |
| Intercept of a moving target | arrival error < 1 m (0.0003 m through the Session) |
| Whole hop through the state machine (1801 frames) | arrives in orbit, position error 0.000 m, view jump 0.0000 rad |
| Time compression (two steppings, same event) | identical |
| Blackbody chromaticities vs the Planckian locus (2856, 5000, 6500, 10000 K) | < 3e-3 |
Mutation checks: flipping the aberration sign or the Doppler denominator fails 15 and 8 GPU checks respectively.

## Findings
- **Back hemisphere precision.** `tan(theta/2) = s/(1+c)` loses all digits for directions within 1e-3 rad of the direction opposite to the motion (c -> -1); the shader now uses `(1-c)/s` there. Found by the "view against the motion" case (8 of 4000 pixels outside tolerance).
- Test geometry bugs again: uniform parameters built for 640x480 and rendered at 960x720 (the disc looked 50 px off the predicted circle); a disc too small for the disc path, so the "centre pixel" test measured the point-source splat (79 % off at D = 83). Both were test errors; the physics was right.
- The forward sky at beta = 0.9999 is a blue-white blob a few degrees wide (the whole forward hemisphere is compressed into it) and everything behind is invisible: expected, and the reason the aesthetic controls exist.

## Not done (moved)
Hipparcos star colours; a waypoint when the straight track passes a body (the track is checked and a warning shown); the destination label during the hop; N-body and the rest of P5.

## Run
```bash
./build/app/orbit-hop --hop earth:jupiter --beta 0.9999 --at 0.5 --shot /tmp/mid.png          # a still, 0 = start .. 1 = arrived
./build/app/orbit-hop --hop earth:jupiter --w 1920 --h 1080 --stops 1 --video hop.mp4   # HUD burned in (libass), + hop.mp4.csv/.ass
./build/app/orbit-hop --body earth      # window: Travel to (or H), choose the destination and speed in the card, Start (Enter)
```
