#!/usr/bin/env bash
# Downloads the surface textures into data/textures (git-ignored) and records their checksums. Idempotent: files that exist are not fetched again.
#
# 1. The planets, the Moon and the Sun: Solar System Scope textures, https://www.solarsystemscope.com/textures/ , distributed under CC BY 4.0
#    ("You may use, adapt, and share these textures for any purpose, even commercially"; the page states they are based on NASA elevation and
#    imagery data; gaps are filled with fictional terrain). Licence page checked 2026-11-23. Credit line for anything published:
#      "Planet textures: Solar System Scope (solarsystemscope.com), CC BY 4.0, based on NASA data."
#
# 2. Pluto, Charon, Io, Europa, Ganymede, Callisto, Titan, Triton: global mosaics from the USGS Astrogeology Science Center (Astropedia,
#    https://astrogeology.usgs.gov/search/map/<slug>, files on https://planetarymaps.usgs.gov/mosaic/). NASA/USGS data, U.S. public domain
#    (USGS: "USGS-authored or produced data and information are considered to be in the U.S. Public Domain",
#    https://www.usgs.gov/information-policies-and-instructions/copyrights-and-credits ; NASA: "generally are not subject to copyright in the
#    United States", https://www.nasa.gov/nasa-brand-center/images-and-media/ ; both checked 2026-11-25). The product pages (also checked
#    2026-11-25) say: Io colour merge, Ganymede, Callisto, Triton "Access Constraints: public domain, Use Constraints: None / Please cite
#    authors"; Europa, Titan, Pluto, Charon "Access Constraints: None" with "Use Constraints: None" (Europa) or "Please cite authors"
#    (Titan, Pluto, Charon). Credits are in CREDITS.md (written below). Each GeoTIFF is converted by tools/make_textures.py (4096x2048 JPEG,
#    east-positive longitude centred on 0, gaps filled) and then deleted; its SHA-256 is checked on download.
#
# 3. v3, Phobos and six moons of Saturn (Mimas, Enceladus, Tethys, Dione, Rhea, Iapetus): USGS Astrogeology global mosaics from the bucket behind
#    its map services (full URLs below; the files carry PDS labels but no credit fields). Same public-domain statements as in 2. The product
#    pages refuse automated clients, so their credit and licence fields were NOT read: CREDITS.md says so, and the owner confirms them by browser.
#    Deimos (only an unattributed basemap exists) and the moons of Uranus (no global mosaic) get no map: a flat albedo.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
cd "$here/../../data"
mkdir -p textures && cd textures
for f in 8k_mercury 4k_venus_atmosphere 8k_earth_daymap 8k_earth_clouds 8k_earth_nightmap 8k_moon 8k_mars 8k_jupiter 8k_saturn 2k_uranus 2k_neptune 8k_sun; do
  [ -s "$f.jpg" ] || curl -fsSL -o "$f.jpg" "https://www.solarsystemscope.com/textures/download/$f.jpg"
done

# body | USGS product slug | file on planetarymaps.usgs.gov/mosaic | SHA-256 of that file (as downloaded 2026-11-25)
usgs=(
  "pluto|pluto_new_horizons_lorri_mvic_global_mosaic_300m|Pluto_NewHorizons_Global_Mosaic_300m_Jul2017_8bit.tif|592b7fb0f88cafa0bedf9f33bb71e983952a250ee8577edf2abfe814b473356b"
  "charon|charon_new_horizons_lorri_mvic_global_mosaic_300m|Charon_NewHorizons_Global_Mosaic_300m_Jul2017_8bit.tif|4a874809e0a33a851cd026b8e4647f5875ed15807e677d413812367509564b00"
  "io|io_galileo_ssi_voyager_color_merged_global_mosaic_1km|Io_GalileoSSI-Voyager_Global_Mosaic_ClrMerge_1km.tif|135f88cb645bfdb4e045b380971ab2ba14e230590c96c9c86cfe7310fda881ac"
  "europa|europa_voyager_galileo_ssi_global_mosaic_500m|Europa_Voyager_GalileoSSI_global_mosaic_500m.tif|a323f0c9ccb47d5af9902ea8297fe81f9a9708795645b80801f103c3f7c9a624"
  "ganymede|ganymede_voyager_galileo_ssi_global_mosaic_1km|Ganymede_Voyager_GalileoSSI_global_mosaic_1km.tif|c2c8d9506b8cf8f7a0a90d823d9052e91c8d9885cf7267fdce8de8216f4df888"
  "callisto|callisto_galileo_voyager_global_mosaic_1km|Callisto_Voyager_GalileoSSI_global_mosaic_1km.tif|e1f0bd2e0e05de605d067d6b5f5ededddaf31ca6c064562a1ca770f15a7dbaa3"
  "titan|titan_cassini_iss_global_mosaic_4005m|Titan_ISS_P19658_Mosaic_Global_4km.tif|ca0fe5f6f9bdba1b6d03245969a42336a010ddc17d636e5e06fffa939d10ca83"
  "triton|triton_voyager_2_global_color_mosaic_600m|Triton_Voyager2_ClrMosaic_GlobalFill_600m.tif|f20ed332e85df469725629b81d3a73ad026897fe561ec59d6245d249a09507db"
  # v3 (downloaded 2026-12-19): the third field is the full URL
  "phobos|Phobos Viking mosaic 40 ppd, DLR control|https://asc-pds-services.s3.us-west-2.amazonaws.com/mosaic/Phobos_Viking_Mosaic_40ppd_DLRcontrol.tif|d7934d5b209e5f31ed26297e1e85a4713d8d0aa2906111ffe4b3d60d02ae0ccb"
  "mimas|Mimas Cassini 8 ppd basemap|https://asc-pds-services.s3.us-west-2.amazonaws.com/wms_basemaps/Saturn/Mimas/Cassini/Mimas_PDS_8ppd_dd360.tif|94ed57366ae1dd0b47376e3b4e86a71263e9833353e3472e19258b59f810ab8f"
  "enceladus|Enceladus Cassini global mosaic 110 m|https://asc-pds-services.s3.us-west-2.amazonaws.com/mosaic/Enceladus_Cassini_mosaic_global_110m.tif|c9d29292141dd986e52b2a24b692df34701d1dabaee69bcb9fb64ebc6baba335"
  "tethys|Tethys Cassini global mosaic 293 m|https://asc-pds-services.s3.us-west-2.amazonaws.com/mosaic/Tethys_Cassini_mosaic_global_293m.tif|40723c3ebfaaa52a657827b37309bc84234811db1cf26a21d086e26aba2b3640"
  "dione|Dione Cassini-Voyager global mosaic 154 m|https://asc-pds-services.s3.us-west-2.amazonaws.com/mosaic/Dione_Cassini_Voyager_mosaic_global_154m.tif|5c5d796c02e3c99fde5dd034e01dd1f25905699a4885843aed445ded955e08b5"
  "rhea|Rhea Cassini-Voyager global mosaic 417 m|https://asc-pds-services.s3.us-west-2.amazonaws.com/mosaic/Rhea_Cassini_Voyager_mosaic_global_417m.tif|ce537c3c93670a0d4ea5a64b99bffb76ff308727eb3eabeee0a38cf9f6f1abc7"
  "iapetus|Iapetus Cassini-Voyager global mosaic 783 m|https://asc-pds-services.s3.us-west-2.amazonaws.com/mosaic/Iapetus_Cassini_Voyager_mosaic_global_783m.tif|eb8acdbed3af495102b6ec6d3efce1f03dc6bc39bb43323c23231ce590494d6e"
)
sum() { if command -v sha256sum >/dev/null; then sha256sum "$@" | cut -d' ' -f1; else shasum -a 256 "$@" | cut -d' ' -f1; fi; }
RELEASE_URL="${OHOP_RELEASE_URL:-https://github.com/AndreFMSantos/orbit-hop/releases/download/v3.0.0}"
PACK_SHA="afaa9a1f7d0dfcb1d38881d5ea6128c8c3c9d95dee343c9a84f1664283a349f8"  # v3: the 15 USGS maps (v2: 8, 0c61fc40...)
need_usgs=0
for b in pluto charon io europa ganymede callisto titan triton phobos mimas enceladus tethys dione rhea iapetus; do
  [ -s "4k_$b.jpg" ] || need_usgs=1
done

tmp=""
trap '[ -z "$tmp" ] || rm -rf "$tmp"' EXIT

if [ "$need_usgs" -eq 1 ] && [ "${OHOP_FROM_SOURCE:-0}" != "1" ]; then
  tmp="$(mktemp -d)"
  if curl -fsSL -o "$tmp/usgs.tar.gz" "$RELEASE_URL/orbit-hop-usgs-maps.tar.gz"; then
    if [ "$(sum "$tmp/usgs.tar.gz")" = "$PACK_SHA" ]; then
      tar -xzf "$tmp/usgs.tar.gz" -C .
      echo "downloaded and verified: orbit-hop-usgs-maps.tar.gz"
    else
      echo "warning: orbit-hop-usgs-maps.tar.gz sha256 mismatch, falling back to USGS GeoTIFFs" >&2
    fi
  fi
fi

for row in "${usgs[@]}"; do
  IFS='|' read -r body slug file sum_expected <<<"$row"
  [ -s "4k_$body.jpg" ] && continue
  [ -n "$tmp" ] || tmp="$(mktemp -d)"
  echo "fetching $body ($slug)"
  case "$file" in
    http*) url="$file"; file="$(basename "$file")" ;;
    *) url="https://planetarymaps.usgs.gov/mosaic/$file" ;;
  esac
  curl -fsSL -o "$tmp/$file" "$url"
  got="$(sum "$tmp/$file")"
  [ "$got" = "$sum_expected" ] || { echo "SHA-256 mismatch for $file: $got (expected $sum_expected); USGS may have replaced the product, re-check its page and licence" >&2; exit 1; }
  uv run "$here/make_textures.py" "$body" "$tmp/$file" "4k_$body.jpg"
  rm -f "$tmp/$file"
done

# 24K & 16K Earth daymaps (NASA Blue Marble, public domain) fetched directly from Wikimedia Commons (24000x12000)
if [ ! -s "24k_earth_daymap.jpg" ]; then
  bm_url="https://upload.wikimedia.org/wikipedia/commons/8/8f/Whole_world_-_land_and_oceans_12000.jpg"
  if ! curl -fsSL -A "orbit-hop/3.0" -o "24k_earth_daymap.jpg.part" "$bm_url"; then
    rm -f "24k_earth_daymap.jpg.part"
    echo "warning: could not fetch 24K Blue Marble; keeping 8k_earth_daymap.jpg" >&2
  else
    mv "24k_earth_daymap.jpg.part" "24k_earth_daymap.jpg"
    if command -v uv >/dev/null 2>&1; then
      uv run --with pillow python3 -c "from PIL import Image; Image.MAX_IMAGE_PIXELS=None; im=Image.open('24k_earth_daymap.jpg'); w,h=im.size; px=im.load(); [px.__setitem__((w-1,y), px[w-2,y]) for y in range(h)]; im.save('24k_earth_daymap.jpg', quality=92)"
    fi
  fi
fi

if [ ! -s "16k_earth_daymap.jpg" ] && [ -s "24k_earth_daymap.jpg" ]; then
  if command -v sips >/dev/null 2>&1; then
    sips -s format jpeg -s formatOptions 90 -z 8192 16384 "24k_earth_daymap.jpg" --out "16k_earth_daymap.jpg" >/dev/null
  elif command -v magick >/dev/null 2>&1; then
    magick "24k_earth_daymap.jpg" -resize 16384x8192\! -quality 90 "16k_earth_daymap.jpg"
  elif command -v uv >/dev/null 2>&1; then
    uv run --with pillow python3 -c "from PIL import Image; Image.MAX_IMAGE_PIXELS=None; Image.open('24k_earth_daymap.jpg').resize((16384,8192), Image.Resampling.LANCZOS).save('16k_earth_daymap.jpg', quality=90)"
  else
    echo "warning: no resizer (sips/magick/uv) found for 16k_earth_daymap.jpg" >&2
  fi
fi

if [ ! -s "43k_night_7.jpg" ]; then
  bm_night_url="https://upload.wikimedia.org/wikipedia/commons/a/af/BlackMarble20161km.jpg"
  if curl -fsSL -A "orbit-hop/3.0" -o "43k_earth_nightmap.jpg.part" "$bm_night_url"; then
    if command -v uv >/dev/null 2>&1; then
      uv run --with pillow python3 -c "from PIL import Image; Image.MAX_IMAGE_PIXELS=None; im=Image.open('43k_earth_nightmap.jpg.part'); [im.crop(((i%4)*10800,(i//4)*10800,(i%4+1)*10800,(i//4+1)*10800)).save(f'43k_night_{i}.jpg',quality=90) for i in range(8)]"
    elif command -v magick >/dev/null 2>&1; then
      for idx in 0 1 2 3 4 5 6 7; do
        ox=$(((idx % 4) * 10800)); oy=$(((idx / 4) * 10800))
        magick "43k_earth_nightmap.jpg.part" -crop "10800x10800+${ox}+${oy}" +repage -quality 90 "43k_night_${idx}.jpg"
      done
    else
      echo "warning: no cropper (uv/magick) found for 43K nightmap; keeping 8k_earth_nightmap.jpg" >&2
    fi
    rm -f "43k_earth_nightmap.jpg.part"
  else
    rm -f "43k_earth_nightmap.jpg.part"
    echo "warning: could not fetch 43K Black Marble nightmap; keeping 8k_earth_nightmap.jpg" >&2
  fi
fi

if command -v sha256sum >/dev/null; then sha256sum ./*.jpg > SHA256SUMS; else shasum -a 256 ./*.jpg > SHA256SUMS; fi
cat > CREDITS.md <<'EOF'
# Texture credits (checked 2026-11-25; Solar System Scope part 2026-11-23; Blue/Black Marble 2026-12-09)

## Sun, planets, Earth's Moon (8k/4k/2k_*.jpg)
Planet textures: Solar System Scope (solarsystemscope.com), CC BY 4.0, based on NASA data.
https://www.solarsystemscope.com/textures/ : "You may use, adapt, and share these textures for any purpose, even commercially."

## Earth 24K & 16K daymaps, 43K nightmap (24k_earth_daymap.jpg, 16k_earth_daymap.jpg, 43k_earth_nightmap.jpg)
NASA Blue Marble (Reto Stockli, NASA Earth Observatory / Goddard Space Flight Center) and NASA Black Marble 2016 (`BlackMarble20161km.jpg`, 43200x21600), U.S. public domain, fetched directly from Wikimedia Commons.

## Pluto, Charon, Io, Europa, Ganymede, Callisto, Titan, Triton (4k_*.jpg)
Global mosaics of the USGS Astrogeology Science Center (Astropedia), converted by code/tools/make_textures.py (resampled to 4096x2048, longitude
east-positive centred on 0 deg, unmapped areas filled with the local/mean colour). NASA/USGS products, U.S. public domain: USGS "USGS-authored
or produced data and information are considered to be in the U.S. Public Domain" (https://www.usgs.gov/information-policies-and-instructions/copyrights-and-credits);
NASA content "generally are not subject to copyright in the United States", NASA to be acknowledged as the source
(https://www.nasa.gov/nasa-brand-center/images-and-media/). Credit line for anything published:
*Moon and dwarf-planet maps: NASA / JPL / USGS Astrogeology Science Center (public domain), see CREDITS.*

| Body | Product (USGS Astropedia page) | Credit as stated on the page | Page licence fields |
|---|---|---|---|
| Pluto | https://astrogeology.usgs.gov/search/map/pluto_new_horizons_lorri_mvic_global_mosaic_300m (LORRI + MVIC, 300 m, Jul 2017) | NASA / Johns Hopkins University Applied Physics Laboratory / Southwest Research Institute / Lunar and Planetary Institute; New Horizons Team | Access: None; Use: Please cite authors |
| Charon | https://astrogeology.usgs.gov/search/map/charon_new_horizons_lorri_mvic_global_mosaic_300m (LORRI + MVIC, 300 m, Jul 2017) | same | Access: None; Use: Please cite authors |
| Io | https://astrogeology.usgs.gov/search/map/io_galileo_ssi_voyager_color_merged_global_mosaic_1km (Galileo SSI + Voyager colour merge, 1 km) | USGS Astrogeology Science Center; Planetary Data System | Access: public domain; Use: None |
| Europa | https://astrogeology.usgs.gov/search/map/europa_voyager_galileo_ssi_global_mosaic_500m (Voyager + Galileo SSI, 500 m, grey) | T. Becker, USGS; B. Archinal, T. Colvin, M. Davies, A. Gitlin, R. Kirk, L. Weller | Access: None; Use: None |
| Ganymede | https://astrogeology.usgs.gov/search/map/ganymede_voyager_galileo_ssi_global_mosaic_1km (Voyager + Galileo SSI, 1 km, grey) | USGS Astrogeology Science Center | Access: public domain; Use: None |
| Callisto | https://astrogeology.usgs.gov/search/map/callisto_galileo_voyager_global_mosaic_1km (Voyager + Galileo SSI, 1 km, grey) | USGS Astrogeology Science Center | Access: public domain; Use: None |
| Titan | https://astrogeology.usgs.gov/search/map/titan_cassini_iss_global_mosaic_4005m (Cassini ISS 938 nm, 4 km, grey; shows the surface through the haze) | Cassini ISS Team; NASA/JPL-Caltech/SSI | Access: None; Use: Please cite authors |
| Triton | https://astrogeology.usgs.gov/search/map/triton_voyager_2_global_color_mosaic_600m (Voyager 2, 600 m, colour) | Lunar and Planetary Institute; NASA / JPL / Dr. Paul Schenk | Access: public domain; Use: Please cite authors |

The Pluto, Charon, Europa and Titan pages do not repeat the words "public domain"; the products are NASA/USGS works covered by the two statements above.
Source files are fetched from https://planetarymaps.usgs.gov/mosaic/ (name and SHA-256 in tools/fetch_textures.sh), converted, then deleted.
Orientation of each map was checked against known surface features (see core/tests/test_textures.cpp).

## Phobos, Mimas, Enceladus, Tethys, Dione, Rhea, Iapetus (4k_*.jpg, v3, fetched 2026-12-19)
Global mosaics of the USGS Astrogeology Science Center, fetched from the storage behind its map services
(https://asc-pds-services.s3.us-west-2.amazonaws.com/, paths and SHA-256 in tools/fetch_textures.sh) and converted like the maps above. NASA/USGS
products covered by the same two public-domain statements. The Astropedia product pages refuse automated clients, so their credit and licence fields
were not read here: the fields below come from the files themselves, and the rest is TO BE CONFIRMED on the product pages.

| Body | Source file | Credit (from the files) | Page licence fields |
|---|---|---|---|
| Phobos | Phobos_Viking_Mosaic_40ppd_DLRcontrol.tif (Viking Orbiter, 40 pixels/degree, DLR control network) | FGDC metadata: originator Phil Stooke; NASA Viking Orbiter images | metadata: Access Constraints None, Use Constraints None (page: to confirm) |
| Mimas | Mimas_PDS_8ppd_dd360.tif (Cassini ISS, 8 pixels/degree) | credit file in the same folder: "NASA_Cassini Imaging Team" | to confirm |
| Enceladus | Enceladus_Cassini_mosaic_global_110m.tif (Cassini ISS, 110 m) | Cassini ISS (NASA/JPL-Caltech/SSI); PDS3 label by USGS | to confirm |
| Tethys | Tethys_Cassini_mosaic_global_293m.tif (Cassini ISS, 293 m) | same | to confirm |
| Dione | Dione_Cassini_Voyager_mosaic_global_154m.tif (Cassini ISS + Voyager, 154 m) | Cassini ISS and Voyager (NASA/JPL-Caltech/SSI); PDS3 label by USGS | to confirm |
| Rhea | Rhea_Cassini_Voyager_mosaic_global_417m.tif (Cassini ISS + Voyager, 417 m) | same | to confirm |
| Iapetus | Iapetus_Cassini_Voyager_mosaic_global_783m.tif (Cassini ISS + Voyager, 783 m) | same | to confirm |

These mosaics are brightness-normalised (each image evened out before mosaicking): they show where the craters, ridges and cliffs are, not the
true light and dark areas (Iapetus' dark leading side is shown far less dark than it is). The ISIS labels of the Enceladus, Rhea and Iapetus files
say "PositiveWest", but the data are east-positive, as the features checked in core/tests/test_textures.cpp show.
Deimos and the moons of Uranus have no map in orbit-hop: Voyager 2 saw only the southern half of Uranus' moons, and the only global map of Deimos
in the USGS storage (wms_basemaps/Deimos/deimoscyl4.jpg) states neither its source nor its terms.
EOF
echo "textures ready: $(ls ./*.jpg | wc -l) maps in $(pwd)"
