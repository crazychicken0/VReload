"""
Finds how each gun's first-person reload animation holds the gun's parts with the left hand, and writes it into the
gun's reload script (data/mod/F4SE/Plugins/VReload/Reloads/*.json) as "holds".

The animations come from FO4VR's own archive (ba2_list.py extracts them to .local/hkx; hkx_anim.py decodes them). Each
script is matched to the animation whose gun parts move as the recording of that gun's reload has them (the parts'
poses against the Weapon bone, time-aligned on the reload's start), so no table of names is needed.

    python hand_holds.py [--hkx <folder>] [--scripts <folder>] [--print] [gun-name-filter ...]

Holds written (all in the weapon's space, the wrist being the LArm_Hand bone):
  - "crank":    the wrist's rotation while it winds, and its offset from the handle's grip point
  - "magazine": the magazine part's pose in the wrist's space while the hand carries it in (how it sits in the hand),
                and the wrist's pose against the magazine as it seats
  - "ammo":     the part an insert step brings (a cell, a canister, a rocket), in the wrist's space while it's carried
"""
import glob
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hkx_anim as h  # noqa: E402

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
SCRIPTS = os.path.join(ROOT, "data", "mod", "F4SE", "Plugins", "VReload", "Reloads")
HKX = os.path.join(ROOT, ".local", "hkx")


def mat_to_quat(m):
    """A rotation matrix (rows) to a quaternion (x, y, z, w)."""
    t = m[0][0] + m[1][1] + m[2][2]
    if t > 0:
        s = math.sqrt(t + 1.0) * 2
        return [(m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s, 0.25 * s]
    if m[0][0] > m[1][1] and m[0][0] > m[2][2]:
        s = math.sqrt(1.0 + m[0][0] - m[1][1] - m[2][2]) * 2
        return [0.25 * s, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s, (m[2][1] - m[1][2]) / s]
    if m[1][1] > m[2][2]:
        s = math.sqrt(1.0 + m[1][1] - m[0][0] - m[2][2]) * 2
        return [(m[0][1] + m[1][0]) / s, 0.25 * s, (m[1][2] + m[2][1]) / s, (m[0][2] - m[2][0]) / s]
    s = math.sqrt(1.0 + m[2][2] - m[0][0] - m[1][1]) * 2
    return [(m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, 0.25 * s, (m[1][0] - m[0][1]) / s]


def quat_to_rows(q):
    x, y, z, w = q
    return [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
            [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
            [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]


def transpose(m):
    return [[m[j][i] for j in range(3)] for i in range(3)]


def game_rows(q):
    """A rotation as the game stores it in a NiMatrix3 (transposed, see key_at)."""
    return [[round(v, 4) for v in row] for row in transpose(quat_to_rows(q))]


def quat_angle(a, b):
    d = abs(sum(a[i] * b[i] for i in range(4)))
    return math.degrees(2 * math.acos(min(1.0, d)))


def key_at(part, t):
    """The recorded part's (translation, quaternion) at recording time t (the nearest key at or before)."""
    keys = part["keys"]
    best = keys[0]
    for k in keys:
        if k[0] <= t:
            best = k
        else:
            break
    # the game stores its matrices transposed: the rotation that turns points is the rows' transpose
    rows = [best[4:7], best[7:10], best[10:13]]
    return best[1:4], mat_to_quat(transpose(rows))


def match_error(script, anim, skeleton, idx):
    """How far the animation's parts are from the recording's, over the reload (units, plus degrees / 10)."""
    shared = [n for n in script["parts"] if n in idx and n.startswith("Weapon")]
    if not shared:
        return None
    weapon = idx["Weapon"]
    errors = []
    start = script["start"]
    steps = 12
    for k in range(steps + 1):
        t_anim = anim["duration"] * k / steps
        world = h.model_pose(skeleton, anim, t_anim)
        for name in shared:
            p, q = h.relative(world, idx[name], weapon)
            rp, rq = key_at(script["parts"][name], start + t_anim)
            errors.append(math.dist(p, rp) + quat_angle(q, rq) / 10.0)
    return sum(errors) / len(errors)


def find_animation(script, candidates, skeleton, idx):
    scored = []
    for path, anim in candidates:
        e = match_error(script, anim, skeleton, idx)
        if e is not None:
            scored.append((e, path, anim))
    scored.sort(key=lambda s: s[0])
    return scored


def palm(world, idx):
    """Between the hand bone and the middle finger's base, as VReload's palm is."""
    a = world[idx["LArm_Hand"]][0]
    b = world[idx["LArm_Finger31"]][0]
    return [(a[i] + b[i]) / 2 for i in range(3)]


def to_weapon(world, idx, p):
    wp, wq = world[idx["Weapon"]]
    return h.q_rotate(h.q_conj(wq), [p[i] - wp[i] for i in range(3)])


def crank_hold(script, anim, skeleton, idx):
    """While the hand winds the crank (the frames the handle turns): the wrist's rotation in the weapon (it barely
    changes; the knob turns in the hand) and its offset from the handle's grip point, averaged. The animation doesn't
    keep the hand rigidly on the knob, so the hand is put on the knob as it is and the offset is the average."""
    crank = script["crank"]
    driver = crank["driver"]
    if driver not in idx:
        return None
    point = script["parts"][driver]["point"]
    step = 1.0 / 60
    samples = []
    last_q = None
    t = 0.0
    while t <= anim["duration"]:
        world = h.model_pose(skeleton, anim, t)
        hp, hq = h.relative(world, idx[driver], idx["Weapon"])
        grip = [hp[i] + v for i, v in enumerate(h.q_rotate(hq, point))]
        wrist_p, wrist_q = h.relative(world, idx["LArm_Hand"], idx["Weapon"])
        if last_q is not None and quat_angle(hq, last_q) / step > 90.0:
            samples.append((t, grip, wrist_p, wrist_q))
        last_q = hq
        t += step
    if len(samples) < 5:
        return None
    offset = [sum(s[2][i] - s[1][i] for s in samples) / len(samples) for i in range(3)]
    spread = max(math.dist([s[2][i] - s[1][i] for i in range(3)], offset) for s in samples)
    mid = samples[len(samples) // 2]
    return {"from": round(samples[0][0], 3), "to": round(samples[-1][0], 3), "wristFromGrip": [round(v, 3) for v in offset],
            "wristRotation": game_rows(mid[3]), "spread": round(spread, 2)}

def magazine_hold(script, anim, skeleton, idx):
    """The magazine's slide line (the straight path the animation moves it out and in along, near the gun) and how
    the hand holds it as it pushes it home: the magazine's pose in the wrist's space at the moment it seats."""
    if "WeaponMagazine" not in idx:
        return None
    mag, hand, weapon = idx["WeaponMagazine"], idx["LArm_Hand"], idx["Weapon"]
    step = 1.0 / 60
    frames = []
    t = 0.0
    while t <= anim["duration"] + 1e-6:
        world = h.model_pose(skeleton, anim, t)
        gp, gq = h.relative(world, mag, weapon)
        hp, hq = h.relative(world, mag, hand)
        frames.append((t, gp, gq, hp, hq))
        t += step
    rest = frames[0][1]
    far = max(range(len(frames)), key=lambda i: math.dist(frames[i][1], rest))
    if math.dist(frames[far][1], rest) < 3.0:
        return None
    # seated again after being out: the first frame back at rest
    seat = next((i for i in range(far, len(frames)) if math.dist(frames[i][1], rest) < 0.3), None)
    if seat is None:
        return None
    # the slide: the way in, over the last stretch before it seats
    near = [frames[i][1] for i in range(far, seat + 1) if math.dist(frames[i][1], rest) < 12.0]
    if len(near) < 2:
        return None
    out = near[0]
    length = math.dist(out, rest)
    if length < 1.0:
        return None
    direction = [(out[i] - rest[i]) / length for i in range(3)]
    # how straight it was: the farthest any point of the stretch is off the line
    def off_line(p):
        d = [p[i] - rest[i] for i in range(3)]
        along = sum(d[i] * direction[i] for i in range(3))
        return math.dist(d, [along * direction[i] for i in range(3)])
    straightness = max(off_line(p) for p in near)
    in_hand = frames[seat]
    return {
        "seatAt": round(in_hand[0], 3),
        "slide": {"rest": [round(v, 3) for v in rest], "out": [round(v, 4) for v in direction], "length": round(length, 2), "offLine": round(straightness, 2)},
        "inWrist": {"translate": [round(v, 3) for v in in_hand[3]], "rotate": game_rows(in_hand[4])},
        "wristDistance": round(math.dist(in_hand[3], [0, 0, 0]), 2),
    }

def ammo_hold(script, anim, skeleton, idx):
    """How the hand holds the part an insert step brings: its pose in the wrist's space, from the longest stretch of the
    step the two move together."""
    step = next((s for s in script["steps"] if s["kind"] == "insert" and s["driver"]), None)
    if not step or step["driver"] not in idx:
        return None
    part, hand = idx[step["driver"]], idx["LArm_Hand"]
    point = script["parts"][step["driver"]]["point"]
    runs, run, last = [], [], None
    t = step["t0"] - script["start"]
    while t <= step["t1"] - script["start"]:
        world = h.model_pose(skeleton, anim, t)
        p, q = h.relative(world, part, hand)
        in_world = [world[part][0][i] + v for i, v in enumerate(h.q_rotate(world[part][1], point))]
        off = math.dist(in_world, palm(world, idx))
        still = last and math.dist(p, last[0]) < 0.35 and quat_angle(q, last[1]) < 3.0
        if off < 14.0 and (still or not run):
            run.append((t, p, q, off))
        else:
            runs.append(run)
            run = [(t, p, q, off)] if off < 14.0 else []
        last = (p, q)
        t += 1.0 / 60
    best = max(runs + [run], key=len)
    if len(best) < 8:
        return None
    t, p, q, off = best[len(best) // 2]
    return {"part": step["driver"], "at": round(t, 3), "frames": len(best), "inWrist": {"translate": [round(v, 3) for v in p], "rotate": game_rows(q)},
            "fromPalm": round(off, 2)}


def main(argv):
    show = "--print" in argv
    argv = [a for a in argv if a != "--print"]
    hkx = HKX
    if "--hkx" in argv:
        i = argv.index("--hkx")
        hkx = argv[i + 1]
        del argv[i:i + 2]
    scripts = SCRIPTS
    if "--scripts" in argv:
        i = argv.index("--scripts")
        scripts = argv[i + 1]
        del argv[i:i + 2]
    filters = [a.lower() for a in argv]
    skeleton = h.load_skeleton(glob.glob(os.path.join(hkx, "**", "Character", "_1stPerson", "CharacterAssets", "skeleton.hkx"), recursive=True)[0])
    idx = {n: i for i, n in enumerate(skeleton["names"])}
    candidates = []
    # the game's, and those of the DLCs and mods, each under a folder of its own (Actors\DLC03\Character\_1stPerson\...)
    for path in sorted(glob.glob(os.path.join(hkx, "Meshes", "Actors", "**", "_1stPerson", "Animations", "**", "WPNReload*.hkx"), recursive=True)):
        try:
            candidates.append((path.split(os.path.join("_1stPerson", "Animations") + os.sep, 1)[1], h.load_animation(path)))
        except IndexError:
            print(f"{path}: not a spline-compressed animation; skipped")
    for name in sorted(os.listdir(scripts)):
        if not name.endswith(".json") or not all(f in name.lower() for f in filters):
            continue
        path = os.path.join(scripts, name)
        with open(path, encoding="utf-8") as fh:
            script = json.load(fh)
        scored = find_animation(script, candidates, skeleton, idx)
        if not scored:
            print(f"{script['gun']}: no animation shares its parts")
            continue
        error, anim_path, anim = scored[0]
        runner = f", next {scored[1][1]} {scored[1][0]:.2f}" if len(scored) > 1 else ""
        holds = {"animation": anim_path.replace("\\", "/"), "matchError": round(error, 2)}
        if script.get("crank"):
            c = crank_hold(script, anim, skeleton, idx)
            if c:
                holds["crank"] = c
        m = magazine_hold(script, anim, skeleton, idx)
        if m:
            holds["magazine"] = m
        a = ammo_hold(script, anim, skeleton, idx) if error < 3.0 else None
        if a:
            holds["ammo"] = a
        print(f"{script['gun']:<28} {anim_path:<52} error {error:6.2f}{runner}  holds: {', '.join(k for k in holds if k in ('crank', 'magazine', 'ammo')) or '-'} {(a['fromPalm'], a['frames']) if a else ''}")
        if not show:
            script["holds"] = holds
            with open(path, "w", encoding="utf-8") as fh:
                json.dump(script, fh, separators=(",", ":"))


if __name__ == "__main__":
    main(sys.argv[1:])
