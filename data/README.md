# data (outside Git)

Ephemerides (.obe), textures and skies live here; sources, sha256 and licences are listed below as they are added.

## ephemeris/orbit-hop.obe (rebuilt by `uv run tools/bake_ephemeris.py bake`)
JPL Horizons API (DE441 planets, satellite kernels), geometric states, ICRF axes, TDB, 1977-01-01 to 2040-01-01 (84 MB). Raw responses are cached in `ephemeris/raw/`.
Horizons data is public JPL data; no personal information is sent. Test fixtures (`code/core/tests/fixtures/horizons_states.json`) are in Git.

## ephemeris/probes.obe (13.7 MB, `uv run tools/bake_ephemeris.py bake_probes`)
Voyager 1 (from 1977-09-05) and 2 (from 1977-08-20), New Horizons (from 2006-01-19), all to 2040; Parker Solar Probe 2018-2030; JWST 2021-2031. Flybys are stored relative to the planet.

## ephemeris/leo_tle.txt (optional, cached by interactive window)
NORAD GP two-line element sets for the ISS (`25544`) and Hubble Space Telescope (`20580`), refreshed in the background from CelesTrak when missing or older than 6 hours in interactive window mode. Bundled fallback TLEs keep the app working offline.

## textures/ (fetched by `code/tools/fetch_textures.sh`, checksums in `textures/SHA256SUMS`)
Solar System Scope textures, https://www.solarsystemscope.com/textures/ , licence CC BY 4.0 as stated on that page (checked 2026-11-23):
"You may use, adapt, and share these textures for any purpose, even commercially." Based on NASA elevation and imagery data; gaps in the maps are filled with
fictional terrain. Credit line for anything published: *Planet textures: Solar System Scope (solarsystemscope.com), CC BY 4.0, based on NASA data.*
Files: 8k Mercury, Earth (day map, clouds, night map), Moon, Mars, Jupiter, Saturn, Sun; 4k Venus (atmosphere); 2k Uranus, Neptune. 8k files are box-filtered on load when needed.

High-resolution Earth maps (NASA Blue Marble and Black Marble 2016, U.S. public domain, fetched from Wikimedia Commons by `code/tools/fetch_textures.sh`):
- `24k_earth_daymap.jpg` (`Whole_world_-_land_and_oceans_12000.jpg`, Reto Stockli / NASA Earth Observatory / GSFC) and resized `16k_earth_daymap.jpg`.
- `43k_night_0..7.jpg` (8 tiles of `10800x10800` cropped from NASA Black Marble 2016 `BlackMarble20161km.jpg`).
- `live_earth_clouds.jpg` (optional, refreshed in the background in interactive window mode from `https://clouds.matteason.co.uk/images/8192x4096/clouds.jpg` when older than 3 hours; used when the simulated date is within +/-3 days of today, falling back to `8k_earth_clouds.jpg` offline or on other dates).

Pluto, Charon, Io, Europa, Ganymede, Callisto, Titan, Triton (`4k_<body>.jpg`, 4096x2048, added 2026-11-25): USGS Astrogeology Science Center global mosaics (Astropedia, https://astrogeology.usgs.gov/ , files on planetarymaps.usgs.gov), NASA/USGS data in the U.S. public domain (USGS copyright page and NASA media guidelines, checked 2026-11-25). Credit line: *Moon and dwarf-planet maps: NASA / JPL / USGS Astrogeology Science Center (public domain).* Per-body product pages, credits and licence fields are in `textures/CREDITS.md` (written by the script); the source GeoTIFF names and SHA-256 are in `code/tools/fetch_textures.sh`. `code/tools/make_textures.py` converts each mosaic (east-positive longitude centred on 0, gaps filled with the mean colour); the sources are deleted after conversion. Single-band maps (Europa, Ganymede, Callisto, Titan, Pluto, Charon) are neutral grey; Io and Triton are colour. Orientation was verified on known features and Horizons sub-spacecraft longitudes (see `code/core/tests/test_textures.cpp`). Phobos and Deimos have no texture.

## sky/
NASA SVS Deep Star Maps 2020 (`starmap_2020_8k.exr`), fetched by `code/tools/fetch_sky.sh`; credit in `CREDITS.md`.
