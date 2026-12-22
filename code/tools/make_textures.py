# /// script
# requires-python = ">=3.10"
# dependencies = ["numpy", "pillow", "tifffile", "scipy"]
# ///
"""Converts the public-domain USGS/NASA global mosaics (GeoTIFF, simple cylindrical) into the maps orbit-hop loads from data/textures:
4096x2048 sRGB JPEG, equirectangular, longitude -180..180 EAST positive with 0 deg at the centre (the shader's u = 0.5 + lon_east / 360),
north up, so the file is directly usable like the Solar System Scope maps.

  uv run tools/make_textures.py <body> <input.tif> <output.jpg> [--preview preview.png]

Per source (SOURCES below) the longitude direction, the longitude of the left edge and the image size were taken from the Astropedia page and then
CHECKED against known surface features (the checks are in core/tests/test_textures.cpp and were repeated by eye with --shot); two of the labels
were wrong or ambiguous, see the comments.

Gaps (pixels that are exactly 0 in every channel: unmapped polar caps and hemispheres) are not left black: the mapped colour is extended into
the gap by normalised convolution at growing scales and fades to the mean colour of the mapped area, blended with a soft edge. A map that
brightens or darkens at the seam is better than black holes, which the Bond-albedo rescaling would also count into the mean.
"""
import sys
import numpy as np
import tifffile
from PIL import Image
from scipy import ndimage

W, H = 4096, 2048

# body -> (mirror, left_edge_east_deg)
#   mirror: the image's x axis increases with WEST longitude, so it is flipped to east-positive.
#   left_edge_east_deg: the east longitude of the left edge once the image is east-positive (0 for the 0..360 maps, -180 for the -180..180 ones).
SOURCES = {
    "io": (False, -180.0),
    "europa": (False, 0.0),
    "ganymede": (False, 0.0),
    "callisto": (False, 0.0),
    "titan": (False, 0.0),
    "triton": (False, -180.0),
    "pluto": (False, 0.0),
    "charon": (False, -180.0),   # page says "0 to 360" but the GeoTIFF (ProjNatOriginLong 0) and the data agree on -180..180: the sharp encounter hemisphere is at 0
    # v3 small moons. Checked 2026-12-19 by eye on previews and full-resolution crops with the USGS Gazetteer centre points drawn on them (east
    # longitude, asc-planetarynames-data *_nomenclature_center_pts): every one of these is stored east-positive, -180..180, although the ISIS labels
    # of Enceladus, Rhea and Iapetus say "LongitudeDirection = PositiveWest" (with Ali Baba and Aladdin, Inktomi, Turgis and Engelier where the
    # east reading puts them, and not mirrored). Mimas (a Map-a-Planet basemap, 0..360) has Herschel at 248.2 E.
    "phobos": (False, -180.0),     # Stickney (311 E = -49) with Limtoc inside it
    "mimas": (False, 0.0),
    "enceladus": (False, -180.0),
    "tethys": (False, -180.0),     # Odysseus 231.1 E, Penelope 110.8 E
    "dione": (False, -180.0),      # Aeneas 313.7 E, the bright Padua Chasmata 112.8 E
    "rhea": (False, -180.0),
    "iapetus": (False, -180.0),
}


def read_rgb(path):
    a = tifffile.imread(path)
    if a.ndim == 3 and a.shape[0] in (3, 4) and a.shape[2] > 4:   # planar configuration (bands first), as the Io and Triton colour mosaics are stored
        a = np.moveaxis(a, 0, 2)
    if a.ndim == 2:
        a = a[:, :, None]
    if a.shape[2] == 1:
        a = np.repeat(a, 3, axis=2)
    return a[:, :, :3]


def box_resize(img, w, h):
    """Area-average one float32 channel to (w, h)."""
    return np.asarray(Image.fromarray(img, mode="F").resize((w, h), Image.BOX), dtype=np.float32)


def convert(body, src):
    mirror, left = SOURCES[body]
    a = read_rgb(src)
    nodata = ~a.any(axis=2)                                 # exactly 0 in every channel
    nodata = ndimage.binary_opening(nodata, structure=np.ones((5, 5), bool))   # a few black pixels inside the map are data
    valid = (~nodata).astype(np.float32)
    chans = []
    for c in range(3):
        chans.append(box_resize(a[:, :, c].astype(np.float32) * valid, W, H))
    cov = box_resize(valid, W, H)
    del a, nodata, valid
    rgb = np.stack(chans, axis=2)
    if mirror:
        rgb, cov = rgb[:, ::-1], cov[:, ::-1]
    shift = int(round((left + 180.0) / 360.0 * W)) % W
    rgb, cov = np.roll(rgb, shift, axis=1), np.roll(cov, shift, axis=1)
    # mapped colour per output pixel (valid pixels only), extended into the gaps
    col = rgb / np.maximum(cov, 1e-6)[:, :, None]
    mapped = cov > 0.5
    if mapped.all():
        return np.clip(col, 0, 255)
    mean = col[mapped].mean(axis=0)
    fill = np.empty_like(col)
    for c in range(3):
        num_total = np.zeros((H, W), np.float32)
        den_total = np.zeros((H, W), np.float32)
        remaining = np.ones((H, W), np.float32)
        for sigma in (3, 12, 48, 192):
            num = ndimage.gaussian_filter(np.where(mapped, col[:, :, c], 0).astype(np.float32), sigma, mode=("nearest", "wrap"))
            den = ndimage.gaussian_filter(mapped.astype(np.float32), sigma, mode=("nearest", "wrap"))
            est = num / np.maximum(den, 1e-6)
            wgt = np.clip(den / 0.25, 0, 1)                  # trust the scale once a quarter of its window is mapped
            num_total += remaining * wgt * est
            remaining = remaining * (1 - wgt)
        fill[:, :, c] = num_total + remaining * mean[c]      # what no scale reached fades to the mean colour
    alpha = ndimage.gaussian_filter(mapped.astype(np.float32), 2.0, mode=("nearest", "wrap"))
    alpha = np.clip((alpha - 0.2) / 0.6, 0, 1)[:, :, None]   # soft edge
    out = alpha * np.where(mapped[:, :, None], col, fill) + (1 - alpha) * fill
    return np.clip(out, 0, 255)


def main():
    if len(sys.argv) < 4 or sys.argv[1] not in SOURCES:
        sys.exit(__doc__)
    body, src, dst = sys.argv[1:4]
    out = convert(body, src).astype(np.uint8)
    Image.fromarray(out, "RGB").save(dst, quality=93, subsampling=0, optimize=True)
    print(f"{body}: wrote {dst} {out.shape[1]}x{out.shape[0]}, mean {out.reshape(-1, 3).mean(axis=0).round(1)}")
    if "--preview" in sys.argv:
        Image.fromarray(out, "RGB").resize((1600, 800), Image.LANCZOS).save(sys.argv[sys.argv.index("--preview") + 1])


if __name__ == "__main__":
    main()
