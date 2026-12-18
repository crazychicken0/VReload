"""
Shows how each part of a reload script moves, to write a recipe from (tune_reloads.py --recipe): when its grab point is
where, how far it has turned, and when it's hidden (H).

    python tools/reload-anims/part_motion.py <script.json> ...
"""
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from build_reloads import apply  # noqa: E402


def turned(a, b):
    trace = sum(x * y for x, y in zip(a[4:13], b[4:13]))
    return math.degrees(math.acos(max(-1.0, min(1.0, (trace - 1.0) / 2.0))))


def main(paths):
    if not paths:
        raise SystemExit(__doc__)
    for path in paths:
        with open(path, encoding="utf-8") as fh:
            script = json.load(fh)
        print(f"== {script['gun']} ({path})")
        for name, part in script["parts"].items():
            print(f"  {name}, taken at {part['point']} in its own space")
            last, line = None, []
            for key in part["keys"]:
                at, angle, hidden = apply(key[1:13], part["point"]), turned(key, part["keys"][0]), bool(key[13])
                if last is None or math.dist(at, last[0]) > 1.0 or abs(angle - last[1]) > 8.0 or hidden != last[2]:
                    line.append(f"{key[0]:.2f}s ({at[0]:.1f}, {at[1]:.1f}, {at[2]:.1f}) {angle:.0f} deg{' H' if hidden else ''}")
                    last = (at, angle, hidden)
            print("     " + "\n     ".join(line))


if __name__ == "__main__":
    main(sys.argv[1:])
