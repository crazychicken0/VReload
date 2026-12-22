"""
Builds VReload's reload scripts from the game's own reload animations, as the hold survey recorded them
(ReloadRecorder): for each gun, the steps of its reload in order, the part of the gun that drives each one, the path the
player's hand moves it along, and every moving part's pose through the animation, so the gun shows each step as the
player works it.

    python -I tools/reload-anims/build_reloads.py               # every recording -> data/mod/F4SE/Plugins/VReload/Reloads
    python -I tools/reload-anims/build_reloads.py Laser --print # one, its steps printed, nothing written
    python -I tools/reload-anims/build_reloads.py --dir <recordings> --out <folder>

A step is cut where a part starts or stops moving, or turns back. Its driver is the part whose grab point travels
farthest in it, and its kind:

- "eject": the gun's ammo part (a magazine, a cell, a canister) leaving the gun; played on its own.
- "insert": the ammo part going back in; the player brings one from the pouch and pushes it along the path's end.
- "move": any other part (a lever, a bolt, a cover, a cylinder, the barrels): the player grabs it and moves it along
  its path.

The output is one JSON file per gun, <form id>_<name>.json, read by VReload's ReloadScripts. A mod's gun goes to
addons/<plugin>/ instead, a folder that installs as it is (docs/ADDONS.md).
"""

import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import analyze  # noqa: E402

# a part counts as moving when its grab point travels this far (units) or it turns this much (degrees)
MOVES = 1.5
TURNS = 10.0
# frames closer than this (seconds) are one boundary
MERGE = 0.08
# a step shorter than this (seconds) or whose driver travels less than MOVES is folded into its neighbor
SHORTEST = 0.1
# the ammo part leaves the gun when its grab point goes this far from its seat (units)
LEAVES = 20.0  # an ammo part that goes this far from the gun is taken out (a cell, a canister); nearer, it is a breech that opens
# parts never driven by the hand: the gun's physics bone, lights, and parts that jump to the origin (not on this mesh)
IGNORED = ("LagBone", "PtLight")
# the ammo part, by its node's name
AMMO_PARTS = ("WeaponMagazine",)


def mat(values):
    return [values[3:6], values[6:9], values[9:12]]


def apply(values, point):
    """A point in a part's own space to the weapon's space, through the part's pose (translation, rotation rows as the
    game stores them). Fallout 4's matrices are stored transposed: a point goes through the rows' transpose, as
    MatrixUtils::localToWorldPoint has it (translate + rotate.Transpose() * point)."""
    r = mat(values)
    return [values[0] + r[0][0] * point[0] + r[1][0] * point[1] + r[2][0] * point[2],
            values[1] + r[0][1] * point[0] + r[1][1] * point[1] + r[2][1] * point[2],
            values[2] + r[0][2] * point[0] + r[1][2] * point[1] + r[2][2] * point[2]]

def is_addon(header):
    """A gun of a mod's, which its add-on finds by its plugin."""
    return header.get("plugin", "").lower() not in ("", "fallout4.esm")


def addon_place(script):
    """Where a mod's gun goes: an add-on's folder, laid out to install as it is, and the file's name in it."""
    stem = os.path.splitext(script["plugin"])[0]
    name = "".join(c if c.isalnum() else "_" for c in script["gun"])
    return os.path.join("addons", stem, "F4SE", "Plugins", "VReload", "Reloads", stem), f"{script['formId']}_{name}.json"


# with the reload animation's left hand (palm_at): how near the palm a part's grab point passes for the hand to work it
TOUCH = 6.0


def build(path, palm_at=None):
    """palm_at(t), optional: the reload animation's left palm in the weapon's space at animation time t. With it, a
    step is the hand's only if the palm touches its part, and a part that leaves the gun is its ammo."""
    header, frames, end = analyze.load(path)
    if not frames or not end or end.get("end") != "refilled":
        return None
    tree = {entry[0]: entry for entry in header["tree"]}
    parents = {entry[0]: entry[1] for entry in header["tree"]}
    tracks = analyze.tracks(frames)
    t0 = frames[0]["ms"]
    times = [(f["ms"] - t0) / 1000.0 for f in frames]

    # the reload's window: from the reload state's start to its end (else the whole recording)
    def event_time(name):
        for i, f in enumerate(frames):
            if any(e == name or e.startswith(name + "|") for e in f.get("ev", [])):
                return times[i]
        return None

    start = event_time("reloadStateEnter") or 0.0
    stop = event_time("reloadStateExit") or times[-1]
    refill = next((times[i] for i, f in enumerate(frames) if f.get("ammo", -1) > 0), None)
    window = [i for i, t in enumerate(times) if start - 0.05 <= t <= stop + 0.05]

    def grab_point(name):
        entry = tree.get(name)
        if entry and len(entry) >= 6 and entry[5] > 0.5:
            return entry[2:5]
        return [0.0, 0.0, 0.0]

    # the parts that move in the window, with their grab point's path
    parts = {}
    for name, track in tracks.items():
        if name in IGNORED or any(name.startswith(x) for x in IGNORED):
            continue
        states = [track[i] for i in window if track[i] is not None]
        if len(states) < 2:
            continue
        if any(abs(s[0][0]) < 1e-4 and abs(s[0][1]) < 1e-4 and abs(s[0][2]) < 1e-4 for s in states):
            continue  # jumps to the weapon's origin: a node this mesh doesn't place
        rest = states[0][0]
        if math.dist(rest[:3], [0, 0, 0]) > 150:
            continue
        # a node that jumps across the gun in one frame isn't animated, it's placed late (an optic of another mesh)
        # (but an ammo part thrown far away is swapped for the new one out of sight: the Acid Soaker's tank)
        if any(math.dist(states[k][0][:3], states[k - 1][0][:3]) > 25 and not (name in AMMO_PARTS and math.dist(states[k - 1][0][:3], rest[:3]) > 2 * LEAVES)
               for k in range(1, len(states))):
            continue
        point = grab_point(name)
        handles = [apply(track[i][0], point) if track[i] else None for i in window]
        reach = max(math.dist(h, handles[0]) for h in handles if h)
        turn = max(analyze.angle_between(s[0][3:], rest[3:]) for s in states)
        hides = any(s[1] != states[0][1] for s in states)
        if reach < MOVES and turn < TURNS and not hides:
            continue
        parts[name] = {"handles": handles, "reach": reach, "turn": turn, "hides": hides, "point": point}

    # the top of each moving chain drives; a part under a moving part rides on it
    def under_moving(name):
        parent = parents.get(name)
        while parent:
            if parent in parts:
                return True
            parent = parents.get(parent)
        return False

    drivers = {n: p for n, p in parts.items() if not under_moving(n) and (p["reach"] >= MOVES)}

    # boundaries: where a driver starts or stops moving, or turns back (its farthest point from where it started)
    speed_floor = 0.04
    bounds = set()
    for name, p in drivers.items():
        h = p["handles"]
        moving = [i for i in range(1, len(h)) if h[i] and h[i - 1] and math.dist(h[i], h[i - 1]) > speed_floor]
        if not moving:
            continue
        runs, run = [], [moving[0]]
        for i in moving[1:]:
            if i - run[-1] <= 3:
                run.append(i)
            else:
                runs.append(run)
                run = [i]
        runs.append(run)
        for run in runs:
            a, b = run[0] - 1, run[-1]
            bounds.add(times[window[a]])
            bounds.add(times[window[b]])
            far = max(range(a, b + 1), key=lambda i: math.dist(h[i], h[a]) if h[i] else -1)
            if 0 < far - a and far < b and math.dist(h[far], h[a]) > MOVES and math.dist(h[far], h[b]) > MOVES:
                bounds.add(times[window[far]])
    bounds = sorted(bounds)
    merged = []
    for t in bounds:
        if merged and t - merged[-1] < MERGE:
            continue
        merged.append(t)

    def index_at(t):
        return min(window, key=lambda i: abs(times[i] - t))

    def touch(name, ka, kb):
        """How near the animation's palm comes to the part's grab point in a span (window indexes)."""
        h = drivers[name]["handles"]
        near = [math.dist(h[k], palm) for k in range(ka, kb + 1) if h[k] and (palm := palm_at(times[window[k]] - start)) is not None]
        return min(near) if near else math.inf

    def leaves(name, seg):
        rest = drivers[name]["handles"][0]
        return max(math.dist(x, rest) for x in seg) > LEAVES

    # the steps: each span between boundaries in which a driver travels, driven by the one that travels farthest (with
    # the hand: the farthest the palm works, else a part that leaves the gun; the gun's own motions aren't steps)
    steps = []
    for a, b in zip(merged, merged[1:]):
        ia, ib = index_at(a), index_at(b)
        ka, kb = window.index(ia), window.index(ib)
        best = None
        for name, p in drivers.items():
            h = p["handles"]
            seg = [x for x in h[ka:kb + 1] if x]
            if len(seg) < 2:
                continue
            travel = sum(math.dist(seg[i], seg[i - 1]) for i in range(1, len(seg)))
            if travel < MOVES:
                continue
            rank = (0 if palm_at is None else (2 if touch(name, ka, kb) < TOUCH else 1 if leaves(name, seg) else 0), travel)
            if best is None or rank > best[1]:
                best = (name, rank, seg)
        if best is None or b - a < SHORTEST * 0.5 or (palm_at is not None and best[1][0] == 0):
            continue
        name, _, seg = best
        rest = drivers[name]["handles"][0]
        kind = "move"
        if (name in AMMO_PARTS or palm_at is not None) and leaves(name, seg):
            kind = "eject" if math.dist(seg[-1], rest) > math.dist(seg[0], rest) else "insert"
        # a seated magazine shaken while the bolt is pulled (the pipe gun's): the bolt is what the hand works
        if kind == "move" and name in AMMO_PARTS and "WeaponBolt" in drivers:
            bolt = [x for x in drivers["WeaponBolt"]["handles"][window.index(ia):window.index(ib) + 1] if x]
            if len(bolt) >= 2 and math.dist(bolt[0], bolt[-1]) >= MOVES:
                name, seg = "WeaponBolt", bolt
        if steps and steps[-1]["driver"] == name and steps[-1]["kind"] == kind and abs(steps[-1]["t1"] - a) < 1e-6:
            # the same part going on the same way: one step
            steps[-1]["t1"] = b
            steps[-1]["path"] += [[round(v, 2) for v in x] for x in seg[1:]]
            continue
        steps.append({"kind": kind, "driver": name, "t0": round(a, 3), "t1": round(b, 3),
                      "path": [[round(v, 2) for v in x] for x in seg]})

    # a move that brings its part back to where it rested before the reload closes the gun (the barrels up, the
    # cylinder in, a cover shut): a flick of the gun can do it, as with a real break action or revolver
    for s in steps:
        if s["kind"] == "move" and s["driver"] in drivers:
            rest = drivers[s["driver"]]["handles"][0]
            if rest and math.dist(s["path"][0], rest) > MOVES and math.dist(s["path"][-1], rest) < 0.35 * math.dist(s["path"][0], rest):
                s["closes"] = True

    # a gun loaded with loose rounds (a shotgun's shells, a revolver's rounds, a bolt action's) has no part that brings
    # them: the hands load them in a gap between the steps, with the parts open. That gap gets a load step: the hand
    # brings rounds from the pouch to the chamber, there where the part opened last (its origin: the hinge, the crane,
    # the open bolt). The gap with the game's MagIn sound, else the longest one.
    if steps and not any(s["kind"] == "insert" for s in steps) and header.get("capacity", 0) > 0:
        mag_in = next((times[i] for i, f in enumerate(frames)
                       if any(e.startswith("SoundPlay|") and "MagIn" in e for e in f.get("ev", []))), None)
        gaps = [(steps[k]["t1"], steps[k + 1]["t0"], k) for k in range(len(steps) - 1)]
        gaps.append((steps[-1]["t1"], max(stop, steps[-1]["t1"]), len(steps) - 1))
        chosen = None
        if mag_in is not None:
            chosen = next((g for g in gaps if g[0] - 0.06 <= mag_in <= g[1] + 0.06), None)
        if chosen is None and gaps:
            chosen = max(gaps, key=lambda g: g[1] - g[0])
        if chosen is not None and chosen[1] - chosen[0] >= 0.3:
            a, b, k = chosen
            opened = steps[k]["driver"]
            pose = tracks[opened][index_at(a)] if opened in tracks else None
            point = apply(pose[0], [0.0, 0.0, 0.0]) if pose else steps[k]["path"][-1]
            steps.insert(k + 1, {"kind": "insert", "driver": "", "t0": round(a, 3), "t1": round(max(b, a + 0.1), 3),
                                 "path": [[round(v, 2) for v in point]], "load": True})

    # a part that turns about its own origin in a step (a hinge, a crane, a crank) rather than sliding: its origin stays
    # put while its grab point travels. Its pivot and axis, in the weapon's space, and how far it turns
    def turning(s):
        track = tracks.get(s["driver"])
        if not track:
            return None
        ka, kb = index_at(s["t0"]), index_at(s["t1"])
        origins = [apply(track[i][0], [0.0, 0.0, 0.0]) for i in range(ka, kb + 1) if track[i]]
        if len(origins) < 2 or max(math.dist(o, origins[0]) for o in origins) > 1.5:
            return None
        pivot = origins[0]
        arms = [[p[j] - pivot[j] for j in range(3)] for p in s["path"]]
        axis = [0.0, 0.0, 0.0]
        for u, v in zip(arms, arms[1:]):
            c = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]
            axis = [axis[j] + c[j] for j in range(3)]
        norm = math.sqrt(sum(a * a for a in axis))
        if norm < 1e-6:
            return None
        axis = [a / norm for a in axis]

        def flat(u):
            d = sum(u[j] * axis[j] for j in range(3))
            return [u[j] - d * axis[j] for j in range(3)]

        swept = 0.0
        for u, v in zip(arms, arms[1:]):
            fu, fv = flat(u), flat(v)
            lu, lv = math.sqrt(sum(x * x for x in fu)), math.sqrt(sum(x * x for x in fv))
            if lu > 1e-6 and lv > 1e-6:
                swept += math.degrees(math.acos(max(-1.0, min(1.0, sum(fu[j] * fv[j] for j in range(3)) / (lu * lv)))))
        return pivot, axis, swept

    # a hinge that swings open onto the loading (a break action's barrels, a flare gun's, a revolver's cylinder) falls
    # open by itself, as a real one does when its latch is pressed; a part that slides (a bolt, a tank, a slide) or barely
    # turns (a bolt's handle lifted) is worked by hand
    for k in range(len(steps) - 1):
        s, after = steps[k], steps[k + 1]
        if s["kind"] == "move" and not s.get("closes") and after["kind"] == "insert" and after.get("load"):
            t = turning(s)
            if t and t[2] >= 25.0:
                s["opens"] = True

    # a crank, wound round and round (the laser musket's): the hand winds it about its pivot, followed by the angle it
    # has gone round, not by the nearest point of a small circle
    for s in steps:
        if s["kind"] == "move" and not s.get("opens") and not s.get("closes"):
            t = turning(s)
            if t and t[2] >= 150.0:
                s["pivot"] = [round(v, 3) for v in t[0]]
                s["axis"] = [round(v, 4) for v in t[1]]
                s["degrees"] = round(t[2], 1)

    # a gun charged by a hand crank (the laser musket's) and nothing put in: the crank stays live with the gun drawn,
    # each turn a charge. The handle is the part that goes round about its own origin over the reload, on an axis
    # across the gun (the gears inside spin about the barrel and aren't reached)
    crank = None
    if steps and all(s["kind"] == "move" for s in steps):
        for name, p in drivers.items():
            track = tracks.get(name)
            h = [x for x in p["handles"] if x]
            origins = [apply(track[i][0], [0.0, 0.0, 0.0]) for i in window if track and track[i]]
            if len(h) < 3 or not origins or max(math.dist(o, origins[0]) for o in origins) > 1.5:
                continue
            t = turning({"driver": name, "t0": times[window[0]], "t1": times[window[-1]], "path": h})
            if not t or t[2] < 300.0 or abs(t[1][1]) > 0.7:
                continue
            radius = math.dist(h[0], t[0])
            if radius < 2.0:
                continue
            if crank is None or t[2] > crank["swept"]:
                crank = {"driver": name, "pivot": [round(v, 3) for v in t[0]], "axis": [round(v, 4) for v in t[1]],
                         "handle": [round(v, 3) for v in h[0]], "radius": round(radius, 2), "swept": round(t[2], 1)}

    # sounds: each SoundPlay in a step, at its place in the step (0..1)
    for i, f in enumerate(frames):
        for e in f.get("ev", []):
            if not e.startswith("SoundPlay|"):
                continue
            t = times[i]
            step = next((s for s in steps if s["t0"] - 0.06 <= t <= s["t1"] + 0.06), None)
            if step is None and steps:
                step = min(steps, key=lambda s: min(abs(s["t0"] - t), abs(s["t1"] - t)))
            if step:
                span = max(step["t1"] - step["t0"], 1e-3)
                step.setdefault("sounds", []).append({"at": round(min(max((t - step["t0"]) / span, 0.0), 1.0), 3), "sound": e.split("|", 1)[1]})

    # every moving part's pose through the window, for the gun to show each moment (kept where it changes)
    poses = {}
    for name in parts:
        if under_moving(name) and not parts[name]["hides"]:
            continue
        track = tracks[name]
        keys, last = [], None
        for i in window:
            s = track[i]
            if s is None:
                continue
            key = [round(times[i] - 0.0, 3)] + [round(v, 4) for v in s[0]] + [s[1]]
            if last is None or key[1:] != last[1:]:
                keys.append(key)
                last = key
        if keys and keys[-1][0] != round(times[window[-1]], 3):
            keys.append([round(times[window[-1]], 3)] + last[1:])
        poses[name] = {"point": [round(v, 3) for v in parts[name]["point"]], "keys": keys}

    return {
        "gun": header["gun"],
        "formId": header["formId"],
        **({"plugin": header["plugin"], "formId": header["formId"][2:]} if is_addon(header) else {}),
        "ammo": header["ammo"],
        "capacity": header["capacity"],
        "magazine": header["magazine"],
        "start": round(start, 3),
        "stop": round(stop, 3),
        "refill": round(refill, 3) if refill is not None else None,
        "steps": steps,
        "parts": poses,
        **({"crank": crank} if crank else {}),
    }


def main(argv):
    folder = analyze.default_dir()
    root = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
    out = None
    show = "--print" in argv
    argv = [a for a in argv if a != "--print"]
    filters = []
    i = 0
    while i < len(argv):
        if argv[i] == "--dir":
            folder = argv[i + 1]
            i += 2
        elif argv[i] == "--out":
            out = argv[i + 1]
            i += 2
        else:
            filters.append(argv[i].lower())
            i += 1
    for name in sorted(os.listdir(folder)):
        if not name.endswith(".ndjson") or not all(x in name.lower() for x in filters):
            continue
        script = build(os.path.join(folder, name))
        if script is None:
            print(f"{name}: no whole reload recorded; skipped")
            continue
        print(f"{script['gun']} ({script['formId']}): {len(script['steps'])} steps")
        if script.get("crank"):
            c = script["crank"]
            print(f"   crank: {c['driver']} about {c['axis']} at {c['pivot']}, radius {c['radius']}, {c['swept']} deg in the reload")
        for s in script["steps"]:
            sounds = ", ".join(f"{x['sound']}@{x['at']}" for x in s.get("sounds", []))
            p = s["path"]
            print(f"   {s['t0']:5.2f}-{s['t1']:5.2f}s  {s['kind']:<6} {s['driver']:<22} {len(p):3d} points, "
                  f"({p[0][0]:.1f},{p[0][1]:.1f},{p[0][2]:.1f}) -> ({p[-1][0]:.1f},{p[-1][1]:.1f},{p[-1][2]:.1f})  {sounds}{'  [closes]' if s.get('closes') else ''}{'  [opens]' if s.get('opens') else ''}{'  [crank ' + str(s['degrees']) + ' deg]' if s.get('degrees') else ''}")
        if not show and script["steps"]:
            place, file = os.path.join("data", "mod", "F4SE", "Plugins", "VReload", "Reloads"), name.replace(".ndjson", ".json")
            if script.get("plugin"):
                place, file = addon_place(script)
            place = os.path.normpath(out or os.path.join(root, place))
            os.makedirs(place, exist_ok=True)
            with open(os.path.join(place, file), "w", encoding="utf-8") as fh:
                json.dump(script, fh, separators=(",", ":"))
            print(f"   -> {os.path.join(place, file)}")


if __name__ == "__main__":
    main(sys.argv[1:])
