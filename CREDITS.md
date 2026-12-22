# Credits and third-party material

This repository holds only our own code, our own images and the scripts that fetch everything else.

## Software fetched at build time (not redistributed here)

| What | Licence | How it is used |
|---|---|---|
| [GLFW](https://github.com/glfw/glfw) 3.4 | zlib | window and input (CMake FetchContent) |
| [Dear ImGui](https://github.com/ocornut/imgui) 1.93.0 | MIT | panel, timeline and map overlays |
| [volk](https://github.com/zeux/volk), [vk-bootstrap](https://github.com/charles-lunarg/vk-bootstrap), [VulkanMemoryAllocator](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator) | MIT | Vulkan loader, device setup, memory |
| [doctest](https://github.com/doctest/doctest) 2.4.11 | MIT | unit tests |
| [tinyexr](https://github.com/syoyo/tinyexr) 1.0.8 (+ miniz) | BSD-3-Clause | reading the EXR sky map |
| [stb_image](https://github.com/nothings/stb) | public domain / MIT | decoding the JPEG textures |

## Fonts (redistributed here)

| What | Licence | How it is used |
|---|---|---|
| [Noto Sans](https://github.com/notofonts/latin-greek-cyrillic) Regular and Medium 2.015, Latin subset (about 31 KB each) | SIL Open Font License 1.1, full text in `code/app/fonts/OFL.txt` | the UI font, embedded in the binary at build time |

## Data fetched by scripts (not redistributed here)

| What | Credit / licence | Script |
|---|---|---|
| JPL Horizons states (planets, Sun, Moon, Galilean moons, Titan, Triton, Charon; v3: Phobos, Deimos, Mimas, Enceladus, Tethys, Dione, Rhea, Iapetus, Miranda, Ariel, Umbriel, Titania, Oberon and their planets' centres from the JPL satellite ephemerides), DE441 | NASA/JPL-Caltech; public data. API: https://ssd-api.jpl.nasa.gov/doc/horizons.html | `code/tools/bake_ephemeris.py` |
| JPL Horizons probe trajectories (Voyager 1 and 2, New Horizons, Parker Solar Probe, JWST) | NASA/JPL-Caltech and the mission teams; public data | `code/tools/bake_ephemeris.py bake_probes` |
| Test fixtures (Horizons states, light-time vectors, sub-observer points) | same | committed in `code/core/tests/fixtures/` |
| NAIF `pck00011.tpc` rotational elements (IAU 2009) | NASA/JPL NAIF; public data | values copied into `code/core/include/ohop/orientation.hpp` |
| Planet and Moon textures, Earth clouds and night lights | Solar System Scope, CC BY 4.0, based on NASA elevation and imagery data. Credit line: *Planet textures: Solar System Scope (solarsystemscope.com), CC BY 4.0, based on NASA data.* | `code/tools/fetch_textures.sh` |
| NASA Blue Marble 24K/16K Earth daymap (`Whole_world_-_land_and_oceans_12000.jpg`) | Reto Stockli, NASA Earth Observatory / Goddard Space Flight Center, via Wikimedia Commons; U.S. public domain | `code/tools/fetch_textures.sh` |
| NASA Black Marble 2016 43K Earth nightmap (`BlackMarble20161km.jpg`) | NASA Earth Observatory, via Wikimedia Commons; U.S. public domain | `code/tools/fetch_textures.sh` |
| Pluto, Charon, Io, Europa, Ganymede, Callisto, Titan, Triton textures | Global mosaics of the USGS Astrogeology Science Center (Astropedia), NASA/USGS data in the U.S. public domain (checked 2026-11-25): New Horizons LORRI/MVIC (Pluto, Charon; NASA / JHU APL / SwRI / LPI, New Horizons Team), Galileo SSI and Voyager (Io, Europa, Ganymede, Callisto; USGS, T. Becker and others), Voyager 2 (Triton; LPI, NASA/JPL, P. Schenk), Cassini ISS (Titan; NASA/JPL-Caltech/SSI). Credit line: *Moon and dwarf-planet maps: NASA / JPL / USGS Astrogeology Science Center (public domain).* Page URLs and fields per body in `data/textures/CREDITS.md` | `code/tools/fetch_textures.sh`, `code/tools/make_textures.py` |
| Phobos, Mimas, Enceladus, Tethys, Dione, Rhea, Iapetus textures (v3) | Global mosaics of the USGS Astrogeology Science Center, NASA/USGS data in the U.S. public domain: Viking Orbiter (Phobos; P. Stooke, DLR control network), Cassini ISS and Voyager (Saturn's moons; NASA/JPL-Caltech/SSI, Cassini Imaging Team). Same credit line as above. Brightness-normalised mosaics; the product pages' licence fields are to be confirmed (see `data/textures/CREDITS.md`) | `code/tools/fetch_textures.sh`, `code/tools/make_textures.py` |
| NASA SVS *Deep Star Maps 2020* (`starmap_2020_8k.exr`), background sky | NASA/Goddard Space Flight Center Scientific Visualization Studio; Gaia DR2: ESA/Gaia/DPAC. NASA media guidelines | `code/tools/fetch_sky.sh` |
| CelesTrak NORAD GP TLEs for ISS (`25544`) and Hubble (`20580`) | CelesTrak (`https://celestrak.org`); optional background refresh in interactive window mode, with bundled offline fallback TLEs | `code/app/tle_loader.hpp` |
| Global satellite cloud composite (`clouds.jpg`, `8192x4096`) | Matt Eason / satellite imagery composite (`https://clouds.matteason.co.uk/images/8192x4096/clouds.jpg`); optional background refresh in interactive window mode, static offline fallback | `code/app/cloud_loader.hpp` |

## Methods and constants taken from the literature

- Chebyshev fitting of ephemerides: the usual approach of the JPL/NAIF SPK kernels (here a least-squares fit of positions and velocities, degree 11).
- Aberration and the Doppler factor: special relativity; the Penrose-Terrell result for the circular outline of a moving sphere.
- Blackbody colours: CIE 1931 matching functions by the multi-lobe fit of Wyman, Sloan and Shirley (2013), JCGT 2(2).
- Atmosphere coefficients: Nishita et al. (1993) and Bruneton & Neyret (2008) for Earth; representative values for Mars, Venus and Titan (labelled as such in the code).
- Ring boundaries: Cassini ring and gap radii (Saturn), Uranus ring occultation radii, Neptune ring radii (NASA/JPL fact sheets); optical depths are representative.
- Planetary oblateness (J2) and masses (GM): JPL Horizons physical data and the usual values.
- WGS-72 SGP4 orbital propagation: Hoots & Roehrich (1980), *Spacetrack Report No. 3*, for near-Earth satellites (ISS, Hubble), with zero-drag J2-secular fallback outside ±14 days of TLE epoch.
- Eclipse comparison: NASA/Espenak Besselian elements of the total solar eclipse of 2026 August 12 (https://eclipse.gsfc.nasa.gov).
- HDR10: SMPTE ST 2084 (PQ) and ITU-R BT.2020.

## AI assistance

Most of the code and notes were written with AI coding agents under the author's direction; every result was checked against an independent oracle (see `docs/physics/`).
