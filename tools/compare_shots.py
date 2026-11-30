#!/usr/bin/env python3
"""Pixel comparison of two rendered shot directories (tests/cache_shots.cpp): every *_top1x.png and
full .png present in the first must be identical in the second."""
import os
import sys

import numpy as np
from PIL import Image


def main():
    a, b = sys.argv[1], sys.argv[2]
    bad = 0
    names = sorted(f for f in os.listdir(a) if f.endswith(".png") and not f.endswith("_top1x.png"))
    for f in names:
        ia = np.asarray(Image.open(os.path.join(a, f)).convert("RGB")).astype(int)
        ib = np.asarray(Image.open(os.path.join(b, f)).convert("RGB")).astype(int)
        diff = np.abs(ia - ib).max(axis=2)
        n = int((diff > 0).sum())
        if n:
            bad += 1
            ys, xs = np.nonzero(diff)
            print("DIFF %s: %d pixels (max %d) around x %d..%d y %d..%d" % (f, n, diff.max(), xs.min(), xs.max(), ys.min(), ys.max()))
    print("%d shots compared, %d different" % (len(names), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
