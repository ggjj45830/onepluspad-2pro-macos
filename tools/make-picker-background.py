#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Convert a picture into the uncompressed 24-bit BMP the boot picker wants as [ui] background.

The firmware decoder (firmware/boot-manager/PickerBmp.h) accepts uncompressed
bottom-up 24-bit BMPs with dimensions <= PICKER_BMP_MAX_DIM (4096).  This tool
re-encodes any PIL-readable image to exactly that format, covering the target
size while keeping proportions (middle of the long side kept, same rule as the
decoder's cover-scaling), and verifies its own output before writing it.

Usage:
  python3 tools/make-picker-background.py IN.jpg OUT.bmp [--width 2560] [--height 1600]

Requires Pillow (the same optional dependency gen-picker-assets.py uses).
"""
import argparse
import struct
import sys
from pathlib import Path

MAX_DIM = 4096


def cover_crop(img, w: int, h: int):
    """Scale the image to cover w x h, cropping the middle of the long side."""
    sw, sh = img.size
    if sw * h >= w * sh:
        crop_w = max(1, round(sh * w / h))
        x0 = (sw - crop_w) // 2
        box = (x0, 0, x0 + crop_w, sh)
    else:
        crop_h = max(1, round(sw * h / w))
        y0 = (sh - crop_h) // 2
        box = (0, y0, sw, y0 + crop_h)
    from PIL import Image  # local: cover_crop is only used for real conversions

    return img.crop(box).resize((w, h), Image.LANCZOS)


def encode_bmp(img) -> bytes:
    """Encode an RGB image as an uncompressed bottom-up 24-bit BMP."""
    w, h = img.size
    stride = ((w * 3 + 3) // 4) * 4
    data = bytearray(stride * h)
    px = img.load()
    for y in range(h):
        row = (h - 1 - y) * stride  # bottom-up
        for x in range(w):
            r, g, b = px[x, y][:3]
            data[row + x * 3] = b
            data[row + x * 3 + 1] = g
            data[row + x * 3 + 2] = r
    header = struct.pack(
        "<2sIHHIiiiHHIIiiII", b"BM", 54 + len(data), 0, 0, 54,
        40, w, h, 1, 24, 0, len(data), 2835, 2835, 0, 0,
    )
    return header + bytes(data)


class _Gradient:
    """A size + load() stand-in for a PIL image, enough for encode_bmp."""

    def __init__(self, w: int, h: int):
        self.size = (w, h)

    def load(self):
        w, h = self.size
        return {(x, y): ((x * 255) // max(1, w - 1), (y * 255) // max(1, h - 1), 128)
                for y in range(h) for x in range(w)}


def _gradient(w: int, h: int):
    return _Gradient(w, h)


def verify(blob: bytes, w: int, h: int) -> None:
    """Re-check the encoded BMP against the firmware decoder's rules."""
    if len(blob) < 54 or blob[:2] != b"BM":
        raise ValueError("bad magic/header")
    off = struct.unpack_from("<I", blob, 10)[0]
    dib = struct.unpack_from("<I", blob, 14)[0]
    bw, bh = struct.unpack_from("<ii", blob, 18)
    planes, bpp = struct.unpack_from("<HH", blob, 26)
    comp = struct.unpack_from("<I", blob, 30)[0]
    stride = ((w * 3 + 3) // 4) * 4
    if dib != 40 or planes != 1 or bpp != 24 or comp != 0:
        raise ValueError(f"bad DIB fields: dib={dib} planes={planes} bpp={bpp} comp={comp}")
    if not (0 < bw <= MAX_DIM and 0 < bh <= MAX_DIM) or (bw, bh) != (w, h):
        raise ValueError(f"bad dimensions {bw}x{bh}")
    if off != 54 or off + stride * h != len(blob):
        raise ValueError("pixel data does not match header")


def main() -> int:
    try:
        from PIL import Image  # noqa: F401  (used below for real conversions)
    except ImportError:  # pragma: no cover
        if "--selftest" not in sys.argv:
            sys.exit("Pillow is required: python3 -m pip install pillow")

    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("input", type=Path, nargs="?")
    ap.add_argument("output", type=Path, nargs="?")
    ap.add_argument("--width", type=int, default=2560)
    ap.add_argument("--height", type=int, default=1600)
    ap.add_argument("--selftest", action="store_true",
                    help="encode a synthetic gradient and verify, without Pillow or input files")
    args = ap.parse_args()

    if args.selftest:
        blob = encode_bmp(_gradient(args.width, args.height))
        verify(blob, args.width, args.height)
        print(f"selftest ok: {args.width}x{args.height} 24-bit BMP, {len(blob)} bytes (verified)")
        return 0

    if args.input is None or args.output is None:
        sys.exit("input and output paths are required (or use --selftest)")
    if not (0 < args.width <= MAX_DIM and 0 < args.height <= MAX_DIM):
        sys.exit(f"target size must be 1..{MAX_DIM} on both axes")
    img = Image.open(args.input)  # noqa: F821  imported in main()
    img = cover_crop(img.convert("RGB"), args.width, args.height)
    blob = encode_bmp(img)
    verify(blob, args.width, args.height)
    args.output.write_bytes(blob)
    print(f"{args.output}: {args.width}x{args.height} 24-bit BMP, {len(blob)} bytes (verified)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
