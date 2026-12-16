"""Measure magazines' open ends from their meshes, for VReload's magazine add-on files (docs/ADDONS.md).

Prints a [Magazines] table: each magazine's main shape, and the end it goes into the gun from, in that shape's own frame.

    python -I measure.py <source>... [--filter TEXT]...

A source is a .ba2 archive (its .nif files whose path has every --filter text; by default "mag" and "_1.nif", the
first-person magazines), a folder of loose .nif files (searched the same way), or a .nif file (taken whatever its name).

How the open end is found, in order, and named in each line's comment:
- rounds: the magazine has round or casing shapes in its feed lips: the end away from them.
- size variants: two magazines of one folder share their top; the end only the longer one reaches.
- below: neither: the lowest end. Check these in game.
Measure the *_1.nif (first-person) meshes: the game shows those in VR, and their shapes may differ from the world ones.
"""
import os
import re
import sys
import zlib

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ba2  # noqa: E402
import nif  # noqa: E402

ROUND = re.compile(r"bullet|casing|round|shell|cartridge|ammo", re.I)


def sources(args, filters):
    """Yields (name, bytes) of each .nif to measure."""
    def wanted(name):
        return name.lower().endswith(".nif") and all(f.lower() in name.lower() for f in filters)

    for src in args:
        if os.path.isdir(src):
            for root, _, files in os.walk(src):
                for f in files:
                    path = os.path.join(root, f)
                    if wanted(path):
                        yield path, open(path, "rb").read()
        elif src.lower().endswith(".ba2"):
            with open(src, "rb") as fh:
                for name, (_, _, _, _, offset, packed, unpacked, _) in ba2.read_index(src):
                    if wanted(name):
                        fh.seek(offset)
                        data = fh.read(packed or unpacked)
                        yield name, zlib.decompress(data) if packed else data
        else:
            yield src, open(src, "rb").read()


def shapes(data):
    """The shapes of a NIF with their vertices in its root frame: (name, vertices, world matrix)."""
    blocks = nif.parse(data)
    out = []
    nif.walk(blocks, 0, np.eye(4), out)
    return [(b["name"], b["verts"] @ w[:3, :3].T + w[:3, 3], w) for _, _, b, w in out if "verts" in b and len(b["verts"])]


def reach(v, direction):
    c = v.mean(0)
    r = (v - c) @ direction
    return c + direction * r.max(), c + direction * r.min()


def measure(items):
    results = {}
    for name, data in items:
        try:
            found = shapes(data)
        except Exception as e:  # a mesh this reader doesn't know
            print(f"# {name}: unreadable ({e})", file=sys.stderr)
            continue
        body = [f for f in found if not ROUND.search(f[0])]
        if not body:
            continue
        main = max(body, key=lambda f: np.linalg.norm(f[1].max(0) - f[1].min(0)))
        rounds = [f[1] for f in found if ROUND.search(f[0])]
        if rounds:
            direction, how = main[1].mean(0) - np.concatenate(rounds).mean(0), "rounds"
        else:
            direction, how = np.array([0.0, 0.0, -1.0]), "below"
        direction /= np.linalg.norm(direction)
        results[name] = [main, direction, how]
    for name, entry in results.items():
        if entry[2] != "below":
            continue
        v = entry[0][1]
        for other, (other_main, _, _) in results.items():
            if other == name or os.path.dirname(other) != os.path.dirname(name):
                continue
            lo, hi = np.abs(v.min(0) - other_main[1].min(0)), np.abs(v.max(0) - other_main[1].max(0))
            axis = int(np.argmax(np.maximum(lo, hi)))
            if max(lo[axis], hi[axis]) < 1.0:
                continue
            direction = np.zeros(3)
            direction[axis] = -1.0 if lo[axis] > hi[axis] else 1.0
            entry[1], entry[2] = direction, "size variants"
            break
    print("[Magazines]")
    for name, ((shape, v, world), direction, how) in sorted(results.items()):
        bottom, _ = reach(v, direction)
        inv = np.linalg.inv(world)
        local = inv[:3, :3] @ bottom + inv[:3, 3]
        key = shape.split(":")[0]
        key = key if re.fullmatch(r"[A-Za-z0-9_-]+", key) else f'"{key}"'
        print(f"{key} = [{local[0]:.2f}, {local[1]:.2f}, {local[2]:.2f}]  # {os.path.basename(name)}: {how}")


def main():
    args, filters = [], []
    it = iter(sys.argv[1:])
    for a in it:
        if a == "--filter":
            filters.append(next(it))
        else:
            args.append(a)
    if not args:
        print(__doc__)
        sys.exit(1)
    measure(sources(args, filters or ["mag", "_1.nif"]))


if __name__ == "__main__":
    main()
