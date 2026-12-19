"""
Sets the steps of the vanilla guns whose reload build_reloads.py can't tell right from the motion alone: which part the
hand works, which one is the ammo (it drops out by itself, and a new one comes from the pouch), and which bolts a spring
closes. Every path and time still comes from the recorded animation (the script's own parts).

    python tools/reload-anims/tune_reloads.py [--ba2 <archive>] [--print]

Run it after build_reloads.py (and before hand_holds.py and bolt_handles.py); running it again changes nothing. The
archive (FO4VR's "Fallout4 - Meshes.ba2") is read for the laser guns' latch, whose handle is measured from its mesh.

For a mod's gun, the recipe is a file of its own, and the script is the one build_reloads.py wrote:

    python tools/reload-anims/tune_reloads.py --recipe <recipe.json> <script.json> [--print]

    { "steps": [ { "kind": "move", "part": "WeaponBolt", "t0": 0.95, "t1": 1.08 },
                 { "kind": "eject", "part": "WeaponMagazine", "t0": 1.05, "t1": 1.58 },
                 { "kind": "insert", "part": "WeaponMagazine", "t0": 1.59, "t1": 2.33 },
                 { "kind": "move", "part": "WeaponBolt", "t0": 2.70, "t1": 2.81, "closes": true } ],
      "points": { "WeaponBolt": [1.2, 0.0, 2.9] },      the spot to take a part by, in its own space (optional)
      "drop": ["WeaponExtra1"],                         parts to leave alone (optional)
      "hide": { "WeaponMagazineChild1": [1.4, 9.0] } }  a part not shown from one time to another (optional)

part_motion.py shows what moves when, to take the times from. An insert with "load": true and no part is loose rounds,
put in at "at": [x, y, z], in the weapon's space.

A recipe's steps:
    move(part, t0, t1)      the hand takes the part and moves it; closes=True: back to rest (a flick does it too);
                            opens=True: falls open by itself; springs=True: let go, a spring takes it to the path's end
    eject(part, t0, t1)     the part slides out by itself and falls
    insert(part, t0, t1)    the hand brings a new one from the pouch and slides it in
"""
import json
import math
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bolt_handles  # noqa: E402
from build_reloads import apply  # noqa: E402

SCRIPTS = bolt_handles.SCRIPTS
# the recording's frame time: a path's points are this far apart
FRAME = 1.0 / 30.0


def step(kind, part, t0, t1, **flags):
    return {"kind": kind, "driver": part, "t0": t0, "t1": t1, **flags}


def move(part, t0, t1, **flags):
    return step("move", part, t0, t1, **flags)


def eject(part, t0, t1):
    return step("eject", part, t0, t1)


def insert(part, t0, t1):
    return step("insert", part, t0, t1)


LASER = [move("WeaponExtra1", 0.95, 1.08), eject("WeaponMagazine", 1.05, 1.585), insert("WeaponMagazine", 1.589, 2.33),
         move("WeaponExtra1", 2.70, 2.81, closes=True, slap=True)]
GAMMA = [eject("WeaponMagazineChild1", 1.11, 1.62), eject("WeaponMagazineChild2", 1.65, 2.16), insert("WeaponMagazineChild2", 2.48, 3.25)]
FLAMER = [eject("WeaponExtra3", 1.25, 1.87), insert("WeaponExtra3", 2.07, 2.83)]

RECIPES = {
    # the latch on the left side swings open and the cell drops; slapped shut once the new one is in
    "0009983B": {"steps": LASER, "latch": ("WeaponExtra1", r"Meshes\Weapons\LaserWeapons\LaserReceiver.nif", "LaserRifleLatch")},
    "0005A665": {"steps": LASER, "latch": ("WeaponExtra1", r"Meshes\Weapons\LaserWeapons\Institute\Receiver.nif", "LaserRifleLatch"),
                 "drop": ["WeaponTrigger"]},
    "001633CC": {"steps": LASER, "latch": ("WeaponExtra1", r"Meshes\Weapons\LaserWeapons\Institute\Receiver.nif", "LaserRifleLatch"),
                 "drop": ["WeaponTrigger"]},
    # two of its three capacitors are changed: both drop, and they go in together
    "000DDB7C": {"steps": GAMMA, "hide": {"WeaponMagazineChild1": (1.40, 9.0)}},
    "00249820": {"steps": GAMMA, "hide": {"WeaponMagazineChild1": (1.40, 9.0)}},
    "000E5881": {"steps": FLAMER},
    "0020413E": {"steps": FLAMER},
    "0020413F": {"steps": FLAMER},
    "000FF995": {"steps": [move("WeaponExtra1", 0.67, 0.862), eject("WeaponMagazineChild1", 0.93, 1.47), insert("WeaponMagazineChild1", 1.78, 2.28),
                           move("WeaponExtra1", 2.58, 2.771, closes=True)],
                 "drop": ["WeaponMagazineChild2", "WeaponMagazineChild3"]},
    "00100AE9": {"steps": [eject("WeaponMagazineChild1", 1.563, 2.17), insert("WeaponMagazineChild1", 2.20, 2.65),
                           move("WeaponMagazineChild1", 2.963, 3.058, closes=True)]},
    "00171B2B": {"steps": [eject("WeaponMagazine", 0.988, 1.083), insert("WeaponMagazine", 1.59, 2.131)]},
    # the fusion core's handle
    "000E27BC": {"steps": [move("WeaponExtra2", 1.33, 1.46), eject("WeaponMagazine", 1.40, 1.52), insert("WeaponMagazine", 3.592, 3.689),
                           move("WeaponExtra2", 4.165, 4.36, closes=True)],
                 "drop": ["WeaponExtra3"]},
    # the carriage springs forward, the handle hauls it back, and the nuke goes on it
    "000BD56F": {"steps": [move("WeaponMagazine", 0.384, 0.641, opens=True), move("WeaponExtra1", 1.405, 1.785), insert("WeaponMagazineChild2", 3.63, 4.30)],
                 "drop": ["WeaponExtra3"]},
    "000D1EB0": {"steps": [move("WeaponBolt", 0.957, 1.083), eject("WeaponMagazine", 1.083, 1.588), insert("WeaponMagazine", 1.939, 2.64),
                           move("WeaponBolt", 3.246, 3.373, closes=True)]},
    # parts of receivers this mesh doesn't have, which the animation throws to the gun's origin
    "000DF42E": {"steps": [eject("WeaponMagazine", 0.799, 1.051), insert("WeaponMagazine", 1.654, 1.905), move("WeaponBolt", 2.447, 2.573),
                           move("WeaponBolt", 2.764, 2.862, closes=True, springs=True)],
                 "drop": ["WeaponExtra1", "WeaponTrigger", "WeaponOptics1", "WeaponOptics2"]},
    "0014831C": {"steps": [eject("WeaponMagazine", 0.762, 0.987), insert("WeaponMagazine", 1.559, 1.783), move("WeaponBolt", 2.263, 2.391),
                           move("WeaponBolt", 2.584, 2.679, closes=True, springs=True)],
                 "drop": ["WeaponExtra1", "WeaponTrigger", "WeaponOptics1", "WeaponOptics2"]},
}

# guns whose steps are right, but whose bolt or slide a spring closes
SPRINGS = ("00004822", "000DC8E7", "00024F55", "0015B043")

# single-action revolvers, whose hammer is cocked by hand after each shot: its part, and the sound of the game's own
# cocking animation (WPNBoltChargeReady.hkx)
HAMMERS = {"000CE97D": ("WeaponExtra1", "WPNPistolFortyFourReloadCharge"), "0014831B": ("WeaponExtra1", "WPNHandmadePistolRevolverReloadCharge")}


def lerp(a, b, k):
    return [x + (y - x) * k for x, y in zip(a, b)]


def point_at(part, t):
    """The part's grab point at a time of the animation, in the weapon's space."""
    keys = part["keys"]
    before = keys[0]
    for key in keys:
        if key[0] > t:
            if key is before:
                break
            k = (t - before[0]) / (key[0] - before[0])
            # a part that stood still has no key until the frame it moves: it doesn't creep there
            k = max(0.0, 1.0 - (key[0] - t) / FRAME) if key[0] - before[0] > 2 * FRAME else k
            return lerp(apply(before[1:], part["point"]), apply(key[1:], part["point"]), k)
        before = key
    return apply(before[1:], part["point"])


def path_of(part, t0, t1):
    count = max(2, round((t1 - t0) / FRAME) + 1)
    return [[round(v, 2) for v in point_at(part, t0 + (t1 - t0) * i / (count - 1))] for i in range(count)]


def latch_point(part, mesh, shape, archive):
    """The latch's free edge: its shape's vertices farthest from the hinge it turns about, in the node's space."""
    from nif import parse, walk

    out = []
    walk(parse(bolt_handles.read_mesh(mesh, archive)), 0, np.eye(4), out)
    node, verts = None, None
    for _, _, block, world in out:
        if block.get("name") == "WeaponExtra1":
            node = world
        elif node is not None and (block.get("name") or "").startswith(shape) and "verts" in block:
            m = np.linalg.inv(node) @ world
            verts = block["verts"] @ m[:3, :3].T + m[:3, 3]
            break
    keys = part["keys"]
    _, axis = max((bolt_handles.turn(k, keys[0]) for k in keys), key=lambda a: a[0])
    off = np.linalg.norm(verts - np.outer(verts @ axis, axis), axis=1)
    return [round(float(x), 3) for x in verts[off >= bolt_handles.KNOB * off.max()].mean(axis=0)]


def tune(script, recipe, archive):
    sounds = [(s["t0"] + x["at"] * (s["t1"] - s["t0"]), x["sound"]) for s in script["steps"] for x in s.get("sounds", [])]
    for name in recipe.get("drop", []):
        script["parts"].pop(name, None)
    if "latch" in recipe:
        name, mesh, shape = recipe["latch"]
        script["parts"][name]["point"] = latch_point(script["parts"][name], mesh, shape, archive)
    for name, point in recipe.get("points", {}).items():
        script["parts"][name]["point"] = [float(v) for v in point]
    for name, (a, b) in recipe.get("hide", {}).items():
        for key in script["parts"][name]["keys"]:
            if a <= key[0] <= b:
                key[13] = True
    steps = []
    for s in recipe["steps"]:
        path = [s["at"]] if s.get("load") else path_of(script["parts"][s["driver"]], s["t0"], s["t1"])
        made = {"kind": s["kind"], "driver": s["driver"], "t0": s["t0"], "t1": s["t1"], "path": path}
        made.update({k: v for k, v in s.items() if k not in made and k != "at"})
        steps.append(made)
    # each sound with the step it's the sound of, by its name, where the animation plays it; else in the nearest step
    fits = {"MagOut": lambda s: s["kind"] == "eject", "MagIn": lambda s: s["kind"] == "insert",
            "BoltOpen": lambda s: s["kind"] == "move" and not s.get("closes"), "BoltClose": lambda s: s.get("closes")}
    for t, sound in sorted(sounds):
        if "Idle" in sound:
            continue
        fit = next((f for end, f in fits.items() if sound.endswith(end)), None)
        among = [s for s in steps if fit and fit(s)] or steps
        s = min(among, key=lambda s: max(s["t0"] - t, t - s["t1"], 0.0))
        at = min(max((t - s["t0"]) / (s["t1"] - s["t0"]), 0.0), 1.0)
        if s["kind"] == "insert":
            at = max(at, 0.95)  # as it seats
        s.setdefault("sounds", []).append({"at": round(at, 3), "sound": sound})
    for s in steps:
        s.get("sounds", []).sort(key=lambda x: x["at"])
    script["steps"] = steps


def show(name, script):
    print(name)
    for s in script["steps"]:
        length = sum(math.dist(a, b) for a, b in zip(s["path"], s["path"][1:]))
        flags = " ".join(f for f in ("closes", "opens", "springs", "load") if s.get(f))
        heard = ", ".join(f"{x['at']}={x['sound']}" for x in s.get("sounds", []))
        print(f"   {s['kind']} {s['driver']} {s['t0']}-{s['t1']} length {length:.1f} {s['path'][0]} -> {s['path'][-1]} {flags} {heard}")


def tune_file(recipe_path, script_path, only_show):
    with open(recipe_path, encoding="utf-8") as fh:
        recipe = json.load(fh)
    with open(script_path, encoding="utf-8") as fh:
        script = json.load(fh)
    for s in recipe["steps"]:
        s["driver"] = s.pop("part", "")
        if s["driver"] and s["driver"] not in script["parts"]:
            raise SystemExit(f"the recipe moves '{s['driver']}', but the parts that move are {', '.join(script['parts'])}")
        if not s["driver"] and not (s.get("load") and "at" in s):
            raise SystemExit("a step needs a part, or \"load\": true and \"at\": [x, y, z]")
    tune(script, recipe, None)
    show(script_path, script)
    if not only_show:
        with open(script_path, "w", encoding="utf-8") as fh:
            json.dump(script, fh, separators=(",", ":"))


def main(argv):
    if "--recipe" in argv:
        files = [a for a in argv if not a.startswith("--")]
        if len(files) != 2:
            raise SystemExit(__doc__)
        tune_file(files[0], files[1], "--print" in argv)
        return
    archive = os.path.join(bolt_handles.DATA, "Fallout4 - Meshes.ba2")
    if "--ba2" in argv:
        archive = argv[argv.index("--ba2") + 1]
    for name in sorted(os.listdir(SCRIPTS)):
        form = name[:8]
        if form not in RECIPES and form not in SPRINGS and form not in HAMMERS:
            continue
        path = os.path.join(SCRIPTS, name)
        with open(path, encoding="utf-8", newline="") as fh:
            raw = fh.read()
        script = json.loads(raw)
        if form in RECIPES:
            # steps already tuned are kept: their sounds' times are theirs, not the animation's, after the first time
            if [(s["kind"], s["driver"], s["t0"], s["t1"]) for s in script["steps"]] != [(s["kind"], s["driver"], s["t0"], s["t1"]) for s in RECIPES[form]["steps"]]:
                tune(script, RECIPES[form], archive)
            elif "latch" in RECIPES[form]:
                part, mesh, shape = RECIPES[form]["latch"]
                script["parts"][part]["point"] = latch_point(script["parts"][part], mesh, shape, archive)
                for s in script["steps"]:
                    s["path"] = path_of(script["parts"][s["driver"]], s["t0"], s["t1"])
        elif form in SPRINGS:
            last = [s for s in script["steps"] if s["driver"] == "WeaponBolt" and s.get("closes")][-1]
            last["springs"] = True
        if form in HAMMERS:
            script["hammer"], script["hammerSound"] = HAMMERS[form]
        text = json.dumps(script, separators=(",", ":") if '": ' not in raw[:200] else None, ensure_ascii=False, indent=1 if "\n " in raw[:200] else None)
        if "--print" in argv:
            show(name, script)
            continue
        with open(path, "w", encoding="utf-8", newline="") as fh:
            fh.write(text + ("\n" if raw.endswith("\n") else ""))
        print("tuned", name)


if __name__ == "__main__":
    main(sys.argv[1:])
