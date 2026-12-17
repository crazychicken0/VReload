"""
One recording's chosen parts frame by frame, beside both hands, to see which hand works which part and when.

    python -I tools/reload-anims/detail.py <file name part> <node> [<node> ...] [--every N]
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import analyze  # noqa: E402


def main(argv):
    every = 3
    if "--every" in argv:
        i = argv.index("--every")
        every = int(argv[i + 1])
        argv = argv[:i] + argv[i + 2:]
    part, nodes = argv[0].lower(), argv[1:]
    folder = analyze.default_dir()
    name = next(f for f in sorted(os.listdir(folder)) if part in f.lower())
    header, frames, _ = analyze.load(os.path.join(folder, name))
    tracks = analyze.tracks(frames)
    t0 = frames[0]["ms"]
    print(name)
    for i, frame in enumerate(frames):
        if i % every and not frame.get("ev"):
            continue
        hands = frame.get("hands", {})
        cols = [f"{(frame['ms'] - t0) / 1000:5.2f}s ammo {frame.get('ammo', -1):3d}"]
        for node in nodes:
            value = tracks.get(node, [None] * len(frames))[i]
            if value is None:
                cols.append(f"{node}: -")
                continue
            p = value[0][:3]
            near = []
            for hand in ("LArm_Hand", "RArm_Hand"):
                if hand in hands:
                    near.append(f"{hand[0]}{analyze.dist(hands[hand][:3], p):5.1f}")
            cols.append(f"{node}: ({p[0]:6.1f},{p[1]:6.1f},{p[2]:6.1f}){' H' if value[1] else ''} {' '.join(near)}")
        if "LArm_Hand" in hands:
            l = hands["LArm_Hand"]
            cols.append(f"L@({l[0]:6.1f},{l[1]:6.1f},{l[2]:6.1f})")
        if frame.get("ev"):
            cols.append("ev: " + ", ".join(e for e in frame["ev"] if not e.startswith("SoundStop")))
        print(" | ".join(cols))


if __name__ == "__main__":
    main(sys.argv[1:])
