#!/usr/bin/env python3
"""Compare BMP frames. Requires system python3 packages: pillow, numpy."""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

import numpy as np
from PIL import Image


def load_rgb(path: Path) -> np.ndarray:
    im = Image.open(path).convert("RGB")
    return np.asarray(im)


def upscale_nn(arr: np.ndarray, scale: int) -> np.ndarray:
    h, w = arr.shape[:2]
    return arr.repeat(scale, axis=0).repeat(scale, axis=1)


def main() -> int:
    p = argparse.ArgumentParser(description="Compare two BMP images byte-for-byte in RGB.")
    p.add_argument("a", type=Path, help="image A")
    p.add_argument("b", type=Path, help="image B")
    p.add_argument("--scale", type=int, default=1, help="nearest-neighbour upscale factor for A")
    p.add_argument("--rect", type=str, default=None, help="x,y,w,h in B coordinates")
    p.add_argument("--crop-center", type=int, default=None, help="crop both images to the centred W0-wide strip")
    args = p.parse_args()

    a = load_rgb(args.a)
    if args.scale > 1:
        a = upscale_nn(a, args.scale)

    b = load_rgb(args.b)
    if args.crop_center:
        def crop(im):
            o = (im.shape[1] - args.crop_center) // 2
            return im[:, o : o + args.crop_center]
        a, b = crop(a), crop(b)
    if a.shape != b.shape:
        print(f"shape mismatch: A {a.shape} vs B {b.shape}", file=sys.stderr)
        return 1

    if args.rect:
        x, y, w, h = (int(v) for v in args.rect.split(","))
        a = a[y : y + h, x : x + w]
        b = b[y : y + h, x : x + w]

    diff = a != b
    if not diff.any():
        return 0

    pix = diff.any(axis=2)
    ys, xs = np.where(pix)
    count = int(pix.sum())
    x0, x1 = int(xs.min()), int(xs.max())
    y0, y1 = int(ys.min()), int(ys.max())
    print(f"mismatch: {count} pixels, bbox ({x0},{y0})-({x1},{y1})", file=sys.stderr)

    vis = np.zeros_like(b)
    vis[diff.any(axis=2)] = [255, 0, 0]
    vis[~diff.any(axis=2)] = b[~diff.any(axis=2)]
    out = args.b.parent / f"{args.b.stem}_diff.png"
    Image.fromarray(vis).save(out)
    print(f"wrote {out}", file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())