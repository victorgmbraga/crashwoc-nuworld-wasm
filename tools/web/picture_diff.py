#!/usr/bin/env python3
"""Compares two folders of --capture pictures (desktop and web). Needs Pillow and numpy."""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("a", type=Path)
    ap.add_argument("b", type=Path)
    ap.add_argument("--near", type=int, default=8, help="a channel off by more counts as another pixel")
    ap.add_argument("--limit", type=float, default=1.0, help="per cent of other pixels that fail")
    ap.add_argument("--out", type=Path, help="side by side pictures, with the difference")
    args = ap.parse_args()
    bad = found = 0
    for pa in sorted(args.a.rglob("*.png")):
        name = pa.relative_to(args.a)
        pb = args.b / name
        if not pb.is_file():
            continue
        found += 1
        a, b = (np.asarray(Image.open(p).convert("RGB"), dtype=np.int16) for p in (pa, pb))
        if a.shape != b.shape:
            print(f"{name}: {a.shape} and {b.shape}")
            bad += 1
            continue
        d = np.abs(a - b)
        other = 100 * (d.max(axis=2) > args.near).mean()
        bad += other > args.limit
        print(f"{name}: {other:.3f} % other pixels, mean {d.mean():.3f}, most {d.max()}")
        if args.out:
            path = args.out / name
            path.parent.mkdir(parents=True, exist_ok=True)
            Image.fromarray(np.hstack([a, b, np.minimum(d * 8, 255)]).astype(np.uint8)).save(path)
    print(f"{found} pairs, {bad} off")
    return bad > 0 or not found


if __name__ == "__main__":
    raise SystemExit(main())
