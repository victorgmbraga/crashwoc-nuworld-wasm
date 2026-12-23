#!/usr/bin/env python3
"""Compares two --dump states of the same vblank from two builds of the port (native and WebAssembly).

Both are in the PS2's layout, so every byte that is not a pointer must match."""
from __future__ import annotations

import argparse
from collections import Counter
import json
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import ps2_diff  # noqa: E402


# Not the simulation's: addresses kept as integers, and structures sized or shaped by the host's pointers.
HOST = re.compile(r"CMD_\w+$|totalloc$|TempScanStack$|TempStackPtr$|superbuffer$|texanimbuff$|sys_progs$|parprog$|"
                  r"rndrstream_fx_microcode$|struct nutexanimenv_s <- |"
                  r"struct numtl_s <- |struct rndrstream_s <- |(?:bytes|struct shaddata_s) <- CModel\[\d+\]\.shadhdr$")
# A buffer files load through before a chase uses it: the dump reads the file's bytes as the host's structure.
SCRATCH = re.compile(r"\bChase\b")


def keyed(dump: ps2_diff.Dump) -> dict[str, ps2_diff.Block]:
    """The game's variables, and the heap blocks only one path names."""
    count = Counter(b.label() for b in dump.blocks)
    return {b.label(): b for b in dump.blocks if b.name or b.path and count[b.label()] == 1}


def compare(a: ps2_diff.Dump, b: ps2_diff.Dump, fields: ps2_diff.Fields, chasing: bool = False) -> tuple[int, int, list[str]]:
    """Bytes compared, bytes that differ, and a line per block with differences."""
    left, right = keyed(a), keyed(b)
    total = bad = 0
    lines = [f"only in one: {name}" for name in sorted(left.keys() ^ right.keys()) if "<-" not in name]
    for name in sorted(left.keys() & right.keys()):
        if HOST.match(name) or SCRATCH.search(name) and not chasing:
            continue
        x, y = left[name], right[name]
        if len(x.data) != len(y.data):
            lines.append(f"{name}: {len(x.data)} and {len(y.data)} bytes")
            continue
        total += len(x.data)
        if x.data == y.data:
            continue
        pointers = {off + i for block in (x, y) for off, _t, _o in block.relocs for i in range(4)}
        off = [i for i, (p, q) in enumerate(zip(x.data, y.data)) if p != q and i not in pointers]
        if off:
            bad += len(off)
            size = fields.size(x.type) if x.type else 0
            at = [f"[{o // size}].{fields.at(x.type, o % size)[0]}" if size else f"+0x{o:x}" for o in off]
            lines.append(f"{name}: {len(off)} bytes: {' '.join(list(dict.fromkeys(at))[:8])}")
    return total, bad, lines


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("a", type=Path, help="a folder of --dump-dir")
    ap.add_argument("b", type=Path)
    ap.add_argument("--typedb", type=Path)
    ap.add_argument("--chase", action="store_true", help="a level with a chase: compare it too")
    ap.add_argument("--limit", type=int, default=20)
    args = ap.parse_args()
    fields = ps2_diff.Fields(json.loads(args.typedb.read_text(encoding="utf-8")) if args.typedb else None)
    failed = 0
    names = sorted((p.name for p in args.a.glob("*.nwd")), key=lambda n: int(n.split(".")[0]))
    for name in names:
        total, bad, lines = compare(*(ps2_diff.read_dump((d / name).read_bytes()) for d in (args.a, args.b)), fields, args.chase)
        failed += bool(lines)
        print(f"{args.a.name} {name}: {total} bytes, {bad} differ, {len(lines)} blocks")
        for line in lines[:args.limit]:
            print("  " + line)
    return 1 if failed or not names else 0


if __name__ == "__main__":
    sys.exit(main())
