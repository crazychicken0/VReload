"""
Reads the game's reload animations recorded by VReload's hold survey (ReloadRecorder) and says what each one does,
step by step: which parts of the gun move, are hidden or shown, when, how far, and which hand is near them, against the
animation's own events and the moment the gun refilled.

    python -I tools/reload-anims/analyze.py                  # every recording, a summary each
    python -I tools/reload-anims/analyze.py Laser            # the ones whose file name contains "Laser"
    python -I tools/reload-anims/analyze.py --dir <folder>   # recordings elsewhere

The recordings are <My Games>/Fallout4VR/F4SE/VReload/ReloadAnims/*.ndjson. Positions are in the weapon's space
("Weapon" node), in game units (1 unit ~ 1.43 cm).
"""

import json
import math
import os
import sys

MOVED = 0.5  # a part that moves less than this (units) over the reload is still
TURNED = 5.0  # or turns less than this (degrees)
NEAR = 8.0  # a hand this close to a part is said to hold it


def default_dir():
    docs = os.path.join(os.environ.get("USERPROFILE", ""), "Documents")
    return os.path.join(docs, "My Games", "Fallout4VR", "F4SE", "VReload", "ReloadAnims")


def angle_between(a, b):
    """The angle between two rotation matrices given as 9 row-major numbers, in degrees."""
    trace = sum(a[i * 3 + k] * b[i * 3 + k] for i in range(3) for k in range(3))
    return math.degrees(math.acos(max(-1.0, min(1.0, (trace - 1.0) / 2.0))))


def dist(p, q):
    return math.sqrt(sum((p[i] - q[i]) ** 2 for i in range(3)))


def load(path):
    header, frames, end = None, [], None
    with open(path, encoding="utf-8") as fh:
        for line in fh:
            line = line.strip()
            if not line:
                continue
            try:
                row = json.loads(line)
            except json.JSONDecodeError:
                continue  # a line cut off by the game quitting mid-write
            if header is None and "gun" not in row:
                return None, [], None
            if header is None:
                header = row
            elif "end" in row:
                end = row
            else:
                frames.append(row)
    return header, frames, end


def tracks(frames):
    """Each node's state every frame (the last one written carries on)."""
    state, out = {}, {}
    for i, frame in enumerate(frames):
        for name, value in frame.get("n", {}).items():
            state[name] = (value["t"], value["h"])
        for name, value in state.items():
            out.setdefault(name, [None] * len(frames))[i] = value
    return out


def describe(path):
    header, frames, end = load(path)
    if not frames:
        return f"{os.path.basename(path)}: no frames"
    lines = [f"== {header['gun']} ({header['formId']}), ammo '{header['ammo']}' x{header['capacity']}, magazine '{header['magazine']}'"]
    lines.append(f"   {len(frames)} frames, {frames[-1]['ms'] / 1000:.1f} s, ended: {end['end'] if end else '?'}")

    refill = next((f for f in frames if f.get("ammo", -1) > 0), None)
    t0 = frames[0]["ms"]

    def at(frame):
        return f"{(frame['ms'] - t0) / 1000:5.2f}s"

    lines.append(f"   refilled at {at(refill) if refill else 'never'}")
    for frame in frames:
        for event in frame.get("ev", []):
            lines.append(f"   event {at(frame)}  {event}")

    parents = {entry[0]: entry[1] for entry in header["tree"]}
    moving = []
    for name, track in tracks(frames).items():
        known = [(i, v) for i, v in enumerate(track) if v is not None]
        if not known:
            continue
        first_t = known[0][1][0]
        reach = max(dist(v[0][:3], first_t[:3]) for _, v in known)
        turn = max(angle_between(v[0][3:], first_t[3:]) for _, v in known)
        hides = [i for (i, v), (_, w) in zip(known, known[1:]) if v[1] != w[1]]
        if reach < MOVED and turn < TURNED and not hides:
            continue
        # when it starts and stops moving: frames whose state differs from the frame before
        active = [i for (j, v), (i, w) in zip(known, known[1:]) if dist(v[0][:3], w[0][:3]) > 0.05 or angle_between(v[0][3:], w[0][3:]) > 0.5]
        moving.append((name, reach, turn, hides, active, known))

    # a part moving with its parent tells nothing new: only the top moving node of each chain is shown
    names = {m[0] for m in moving}

    def ancestor_moves(name):
        parent = parents.get(name)
        while parent:
            if parent in names:
                return True
            parent = parents.get(parent)
        return False

    lines.append("   parts that move or hide (top of each moving chain):")
    for name, reach, turn, hides, active, known in sorted(moving, key=lambda m: (m[4][0] if m[4] else 10**9)):
        if ancestor_moves(name) and not hides:
            continue
        span = f"{at(frames[active[0]])}-{at(frames[active[-1]])}" if active else "      -      "
        start = known[0][1][0][:3]
        far_i = max(range(len(known)), key=lambda k: dist(known[k][1][0][:3], start))
        far = known[far_i][1][0][:3]
        hide_text = ", ".join(f"{'hidden' if known[[k for k, _ in known].index(i) + 1][1][1] else 'shown'} at {at(frames[i + 1])}" for i in hides) if hides else ""
        # which hand is nearest the part while it moves
        hand_text = ""
        if active:
            best = None
            for i in active:
                hands = frames[i].get("hands", {})
                pos = known[[k for k, _ in known].index(i)][1][0][:3] if i in [k for k, _ in known] else None
                if pos is None:
                    continue
                for hand in ("LArm_Hand", "RArm_Hand"):
                    if hand in hands:
                        d = dist(hands[hand][:3], pos)
                        if best is None or d < best[0]:
                            best = (d, hand)
            if best and best[0] < NEAR:
                hand_text = f", {best[1]} within {best[0]:.1f}"
        lines.append(
            f"     {span}  {name:<40} moves {reach:5.1f} u, turns {turn:5.1f} deg"
            f"  ({start[0]:.1f},{start[1]:.1f},{start[2]:.1f}) -> farthest ({far[0]:.1f},{far[1]:.1f},{far[2]:.1f}){hand_text}"
            + (f"  [{hide_text}]" if hide_text else "")
        )
    return "\n".join(lines)


def main(argv):
    folder = default_dir()
    filters = []
    i = 0
    while i < len(argv):
        if argv[i] == "--dir":
            folder = argv[i + 1]
            i += 2
            continue
        filters.append(argv[i].lower())
        i += 1
    files = sorted(f for f in os.listdir(folder) if f.endswith(".ndjson") and all(x in f.lower() for x in filters))
    for name in files:
        print(describe(os.path.join(folder, name)))
        print()


if __name__ == "__main__":
    main(sys.argv[1:])
