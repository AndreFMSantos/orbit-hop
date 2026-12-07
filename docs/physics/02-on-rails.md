# P2: on rails, always in orbit

Status: done on omarchy, 2026-11-23. Positions are **provisional** (mean elements); P3 replaces them with Horizons fits.

## What exists
| Piece | File | Notes |
|---|---|---|
| Kepler solver, elements -> state | `core/include/ohop/kepler.hpp` | Safeguarded Newton in a bracket `[m, min(m+e, pi)]`; works for every e < 1 |
| Epoch | `timebase.hpp` | `int64` seconds + `double` fraction from J2000; Hinnant calendar; dates are in the epoch's own scale (TDB, no leap seconds) |
| Catalogue | `bodies.hpp` | Sun, 8 planets, Pluto, Moon. Standish Table 1 (with rates), Meeus Moon, JPL radii/masses. Earth is the EM barycentre (up to 4700 km off), the Sun is fixed at the origin |
| Orbit camera | `orbit_camera.hpp` | Circular orbit at the true rate sqrt(GM/r^3); looks at the body centre; free look; teleport settle |
| Session | `app/session.hpp` | body, date, rate, camera, exposure -> shader parameters |
| CLI | `--body NAME --date 'YYYY-MM-DD HH:MM' --dist R --inc --node --phase --fov --stops --auto-exposure` | also in the window |

## Design points
- Everything the camera does is **relative to the body, in double**; only radii-scaled floats reach the GPU. Even the naive route (world position, then subtract) is ~6e-4 px off at Neptune, 0.1 degree FOV.
- **Settle after a teleport**: the displayed view is `q_off * target` with a decaying world-space offset, not a smoothed orientation, so the body stays exactly centred during a steady orbit however fast time runs (a low-pass filter would lag by omega * tau, which grows with the time rate).
- **Physical by default**: sunlight falls as 1/d^2, exposure is a slider in stops. "Auto exposure" meters the focus body (one gain on reflected light, rings and atmospheres; the sky, Sun and city lights never change); it is labelled aesthetic, on by default in the window and off headless. `--stops` and the route field `stops` multiply that gain only. At Saturn (0.011 x Earth's sunlight) the disc is therefore dark with the default exposure; that is correct, not a bug. The sky gain (30) is still an arbitrary unit until P4.
- **Face the Sun on teleport**: the camera starts 0.7 rad before the sub-solar point, so the first view is a lit gibbous disc.
- Only the current body is drawn (single-sphere shader). Neighbours, the Sun and other bodies in the sky arrive with P3/P4.
- Deviation from the plan: the catalogue is a C++ table, not JSON. No runtime file dependency, tests need no data path; P3 brings the baked `.obe` anyway, and JSON returns with hop routes (P6).

## Oracles (core tests, 30 cases, 5571 assertions; ASan/UBSan clean)
- Kepler residual < 1e-12 for e in {0, 1e-6, 0.1, 0.5, 0.9, 0.97}, including M = 1e-12 and pi +- 1e-9.
- Energy and angular momentum to 1e-12; the state returns after T = 2 pi sqrt(a^3/GM) to 1e-9.
- **Independent**: RK4 integration of the two-body problem (40000 steps/orbit) agrees with the analytic orbit to 1e-8 a, at T and T/3. Velocity equals the central difference of position.
- Published sidereal periods (JPL physical-parameters page) vs 2 pi sqrt(a^3/GM): all 9 planets within 1e-3; the mean-longitude rate agrees with the same period. Earth's perihelion/aphelion distance and dates; Moon distance range and sidereal return; the ecliptic pole tilted by the obliquity.
- Calendar: 6 dates against Python `datetime`; 1e6 additions of 1 ms stay within 1e-9 s (a plain double drifts by more than 1e-8).
- Mutation check: perturbing Neptune's a, the obliquity sign, the solver iteration cap, the perifocal rotation and the yaw each fails at least one test.
- GPU (`--selftest`): silhouette of Sun, Moon, Jupiter, Neptune, Pluto, and Neptune/Earth at **2000 radii with FOV 0.1 degree** within 0.08 px.

## The bug the GPU test found
First run of the session silhouette test: at 2000 radii and FOV 0.1 the disc was 245.7 px instead of 309.4 px. The shader computed the discriminant as `b^2 - c` with `c = |o|^2 - R^2`; at 2000 radii both terms are ~4e6 and a float keeps 0.24 of absolute error, against an answer of order 1. Fix: `h = o - b*dir`, `disc = R^2 - |h|^2` (error ~ |o| * 6e-8). After: 309.394 px vs 309.397 px. The CPU `ray_sphere` got the same form.

## Run
```bash
cd 01-Projects/orbit-hop/code
./build/app/orbit-hop --body saturn --date 2026-11-23 --shot /tmp/saturn.png
./build/app/orbit-hop --body neptune --auto-exposure --shot /tmp/n.png
./build/app/orbit-hop                    # window; left/right arrows change body
```
