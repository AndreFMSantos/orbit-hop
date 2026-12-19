# 09: probes and 1977-2040

Status: done on the Mac, 2026-12-07. Not yet run with Vulkan validation layers.

## Data
- Bodies re-baked from 1977: 84,082,976 bytes (26.7 MB for 2020-2040). Horizons off-node states 1977-2019 pass the same limits as 2020-2040 (planets 1 km, moons 5 km).
- Probes: `probes.obe`, 13,675,256 bytes, several series per probe (30 min after launch, 6 h and 1 h at flybys, 8 days in cruise; Parker 3 h, JWST 1 day). Worst fit against Horizons: 130 m in cruise, 18 m near flybys.

## Two ephemerides that disagree
Barycentric probe states minus today's planet centres put Voyager 2 33,413 km from Neptune instead of 29,241 km, 450 s late, and about 5,000 km off at Uranus. Those are the effects on the closest distance; the offset itself, mostly along the track, is 14,184 km at Neptune (our Neptune centre against the one implied by the probe's barycentric and planet-relative states). The probe tracks were reconstructed against older planet ephemerides. Between 5 and 30 days from a flyby the drawn probe therefore differs from Horizons' barycentric state by up to that much, and no fixture covers that stretch. Flyby windows are therefore stored relative to the planet and added to our planet position, fading into the barycentric track between 5 and 30 days from the middle of the window.

## Oracle: NASA mission pages (read 2026-12-07)
Altitudes obtained: V1 Jupiter 276,943 km (page 280,000), Saturn 123,762 (126,000); V2 Jupiter 649,883 (645,000), Saturn 100,423 (101,000), Uranus 81,595 (81,500), Neptune 4,895 (4,800, above the polar radius). Times within 2 minutes.
Two page values were not used: Voyager 2 at Saturn is given as 01:21 UT (Horizons: 03:25), and the New Horizons Pluto distance reads "4,800 miles (7,800 km)" while Horizons gives 12,492 km, which is about 7,800 miles.

## Found on the way
- `Ephemeris::end()` returned the end of the first series; the shared range is now the intersection.
- The selftest kept a pointer into a temporary overlay (use after free).
- The Travel card read `catalogue()[-1]` before a destination was chosen; the release selftest crashed there on macOS.
