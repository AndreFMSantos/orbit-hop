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

