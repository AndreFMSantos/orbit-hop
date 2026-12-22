# P5b: the N-body "what if" mode

`nbody.hpp`: Newtonian point masses for the whole catalogue plus the J2 of the six oblate planets acting on their moons, 4th-order symplectic (Yoshida) composition of the leapfrog, steps of at most 30 s, started from the Horizons state at the chosen date; a `Run` keeps an 8 h history so that the light-time solver can ask for retarded positions (cubic Hermite between 60 s states, error 0.01 m). `Session::set_whatif`, `--whatif --mass jupiter=100`, the What if card of the window (presets, body and factor 0.01-1000, Start). Start moves to the system view at 1 month/s (a moon's mass: the Moons view of its planet at 1 day/s), draws the altered orbits solid and the real ones dashed with a hollow marker where each body would really be, and says in a sentence how far the biggest change is; Back to reality restores masses, date, rate and view. The run starts again from the ephemeris (with a notice) when the date jumps, drops one time step when the integration of a frame averages over 12 ms, and stops at the end of the ephemeris.

## Oracles (core tests)
| Check | Result |
|---|---|
| Two-body problem against the analytic Kepler orbit, one revolution and 0.37 of one (e = 0.5) | 1e-9 of the semi-major axis |
| Energy over 100 days (J2 potential included) | 1.3e-13 relative |
| Angular momentum over 100 days | 1.1e-12 (the J2 torque of fixed axes is allowed) |
| Time reversal (100 days forward, 100 back) | 27 m at up to 4.5e12 m |
| Divergence from DE441 after one year (measured, printed) | Mercury 49 km, Earth 61, Mars 37, Jupiter 1.1, Saturn 1584, Uranus 8594, Neptune 94, Pluto 12, Moon 61 km; Io 697, Europa 465, Ganymede 196, Callisto 43, Titan 1595, Triton 88, Charon 6.5 km |
| Jupiter at 100x mass | Saturn and the Sun are displaced by > 1e9 m within two years |

## What the divergence is
Mercury's 49 km is mostly general relativity (the point-mass model has none); Saturn's and Uranus' 1.6 and 8.6 thousand km are the unmodelled moons (their mass is missing from the planet-only GM and the planet-centre wobble is not followed); asteroids. **Findings:** without J2, Io drifts 598,370 km in a year (more than its orbit radius, a point-mass Jupiter gets the mean motion wrong by 1e-3); with it, 697 km. The J2 potential has to be in the energy to see conservation (5.8e-10 without, 1.3e-13 with).

## Long runs and history (2026-11-25)
`nbody::Run` keeps a 30 h history at 60 s cadence (1802 states at most however long the run; the light-time solver reads it with cubic Hermite). 8 h was too short: a camera at the 150 au limit sees Neptune 20 h back, and 200 au is 27.7 h of light. A lookup older than a full history is counted (`clamped_queries`) and the session shows "Some bodies are further than the simulation remembers" once; Jupiter x100 does reach that (planets thrown out to 60 h of light, 437 au). Measured: 1600 frames at 1 month/s from 2037-11 to the ephemeris end with the camera at 150 au, finite, 1802 states. The result sentence names the body that moved most relative to its planet, checked for Titan (373,049 km after 20 days at x100), Triton (300,076), Charon (14,498), the Moon (643,271) and Io x100 (Ganymede 614,923).


## v3: 31 bodies, pruned pairs, merges (2026-12-19)
With the 13 small moons (see 12-small-moons):
- **Pairs.** The attraction between moons of two different planets is left out, in the forces and in `energy()`, so the model is still an exact Hamiltonian. These were 172 of 465 pairs for pulls below 2e-11 m/s². One 60 Hz frame at 1 month/s now costs 4.35 ms instead of 6.55 ms (2.00 ms for the v2 bodies).
- **Bodies absent at the start.** A small moon with no ephemeris at the start date takes no part and rides on its planet.
- **Merges.** A body closer to one of its ancestors than the two radii merges into it, conserving mass, momentum and centre of mass. It then rides on it, and the window names it.
  - Without merges such a body passed the centre at hundreds of km/s and was flung out.
  - The Jupiter x100 preset now merges Io, Europa, Ganymede and Callisto within 7.1 h. In v2 Io ended 51.8 au away.
  - Titan's sentence at x100 now names Iapetus (509,773 km after 20 days): Titan made 100 times heavier pulls Iapetus further than its own orbit changes.
  - The sentence test uses Charon x10, because x100 makes Charon 12 times heavier than Pluto and the pair collides.

| Check (core) | Result |
|---|---|
| Energy over 100 days (18 bodies) | 9.8e-14 |
| Angular momentum over 100 days | 1.1e-12 |
| Time reversal | 5.9 m |
| Energy, 31 bodies, 10 days | 2.1e-15 |
| Mars x100 | Phobos merges after 450 s, Deimos after 1920 s; momentum change 4.3e-14 |
| Real masses | no merge in 100 days |
