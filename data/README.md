# data (outside Git)

Ephemerides (.obe), textures and skies live here; sources, sha256 and licences are listed below as they are added.

## ephemeris/orbit-hop.obe (26.7 MB, rebuilt by `uv run tools/bake_ephemeris.py bake`)
JPL Horizons API (DE441 planets, satellite kernels), geometric states, ICRF axes, TDB, 2020-01-01 to 2040-01-22. Raw responses are cached in `ephemeris/raw/`.
Horizons data is public JPL data; no personal information is sent. Test fixtures (`code/core/tests/fixtures/horizons_states.json`) are in Git.

## textures/ (fetched by `code/tools/fetch_textures.sh`, checksums in `textures/SHA256SUMS`)
Solar System Scope textures, https://www.solarsystemscope.com/textures/ , licence CC BY 4.0 as stated on that page (checked 2026-11-23):
"You may use, adapt, and share these textures for any purpose, even commercially." Based on NASA elevation and imagery data; gaps in the maps are filled with
fictional terrain. Credit line for anything published: *Planet textures: Solar System Scope (solarsystemscope.com), CC BY 4.0, based on NASA data.*
Files: 8k Mercury, Earth (day map), Moon, Mars, Jupiter, Saturn, Sun; 4k Venus (atmosphere); 2k Uranus, Neptune. 8k files are box-filtered to 4096 wide on load.

Pluto, Charon, Io, Europa, Ganymede, Callisto, Titan, Triton (`4k_<body>.jpg`, 4096x2048, added 2026-11-25): USGS Astrogeology Science Center global mosaics (Astropedia, https://astrogeology.usgs.gov/ , files on planetarymaps.usgs.gov), NASA/USGS data in the U.S. public domain (USGS copyright page and NASA media guidelines, checked 2026-11-25). Credit line: *Moon and dwarf-planet maps: NASA / JPL / USGS Astrogeology Science Center (public domain).* Per-body product pages, credits and licence fields are in `textures/CREDITS.md` (written by the script); the source GeoTIFF names and SHA-256 are in `code/tools/fetch_textures.sh`. `code/tools/make_textures.py` converts each mosaic (east-positive longitude centred on 0, gaps filled with the mean colour); the sources are deleted after conversion. Single-band maps (Europa, Ganymede, Callisto, Titan, Pluto, Charon) are neutral grey; Io and Triton are colour. Orientation was verified on known features and Horizons sub-spacecraft longitudes (see `code/core/tests/test_textures.cpp`). Phobos and Deimos have no texture.

## sky/
NASA SVS Deep Star Maps 2020 (`starmap_2020_8k.exr`), fetched by `code/tools/fetch_sky.sh`; credit in `CREDITS.md`.
