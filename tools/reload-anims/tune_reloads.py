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
put in at "at": [x, y, z], in the weapon's space; with "each": true one at a time, "round" the mesh of one on the gun.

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
# the DLCs' guns, found by plugin: their file names start with the form ID's last six digits, as their recipes' keys do
DLC_SCRIPTS = os.path.join(SCRIPTS, "DLC")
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
    # the double barrel's shells, one at a time
    "092217": {"steps": [move("WeaponMagazine", 0.732, 0.922, opens=True),
                         {"kind": "insert", "driver": "", "t0": 0.922, "t1": 2.702, "load": True, "at": [0.0, 15.42, 0.21], "each": True,
                          "round": "ShotgunShellR"},
                         move("WeaponMagazine", 2.702, 2.829, closes=True)]},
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

# the DLCs' guns, by the last six digits of their form IDs (Reloads\DLC)
WESTERN = [move("WeaponMagazine", 0.65, 0.88, opens=True), {"kind": "insert", "driver": "", "t0": 0.88, "t1": 2.43, "load": True, "at": [-0.4, 5.7, -1.1]},
           move("WeaponMagazine", 2.43, 2.60, closes=True)]
RECIPES.update({
    # Automatron: the Tesla Rifle's latch, as the laser guns'; the Assaultron head takes a cell
    "003E07": {"steps": [move("WeaponBolt", 1.09, 1.23), eject("WeaponMagazine", 1.10, 1.33), insert("WeaponMagazine", 2.23, 3.00),
                         move("WeaponBolt", 3.78, 3.91, closes=True, slap=True)]},
    "0100B7": {"steps": [{"kind": "insert", "driver": "", "t0": 0.42, "t1": 1.0, "load": True, "at": [0.0, 8.5, 5.0]}],
               "drop": ["OmniHeadLaser", "POlasmaBallFX", "Panel01", "Panel02", "Panel03", "Panel04"]},
    # Far Harbor: rounds through the loading gate, and the lever, which the gun hand works, after each shot too
    "02C8B0": {"steps": [{"kind": "insert", "driver": "", "t0": 0.74, "t1": 3.42, "load": True, "at": [-0.4, 12.4, 1.6], "each": True,
                          "round": "LeverActionCartridge001"},
                         move("WeaponExtra3", 3.82, 3.91, cycles=True, gunHand=True),
                         move("WeaponExtra3", 4.05, 4.18, closes=True, cycles=True, gunHand=True)],
               "drop": ["WeaponMagazineChild2", "WeaponMagazineChild3"]},
    # parts of receivers this mesh doesn't have, as the combat rifle's
    "025FC4": {"steps": [eject("WeaponMagazine", 0.84, 1.20), insert("WeaponMagazine", 1.65, 2.19), move("WeaponBolt", 2.75, 2.89),
                         move("WeaponBolt", 3.02, 3.12, closes=True, springs=True)],
               "drop": ["WeaponExtra1", "WeaponTrigger", "WeaponOptics1", "WeaponOptics2"]},
    # the harpoon is gone when it's reloaded: not shown until the new one comes
    "010B81": {"steps": [move("WeaponBolt", 1.08, 1.24), insert("WeaponExtra1", 2.35, 2.90), move("WeaponBolt", 3.64, 3.80, closes=True)],
               "hide": {"WeaponExtra1": (0.0, 2.34)}},
    # Nuka-World: the AK's magazine rocks out and in
    "033B60": {"steps": [eject("WeaponMagazine", 0.78, 1.20), insert("WeaponMagazine", 1.65, 2.17), move("WeaponBolt", 2.72, 2.85),
                         move("WeaponBolt", 2.98, 3.11, closes=True, springs=True)],
               "drop": ["WeaponTrigger", "WeaponOptics1", "WeaponOptics2"]},
    "0415B3": {"steps": WESTERN},
    # the .44 is the same revolver: the hammer, which moves first and last, isn't what opens it
    "000CE97D": {"steps": [move("WeaponMagazine", 0.642, 0.862, opens=True),
                           {"kind": "insert", "driver": "", "t0": 0.862, "t1": 2.481, "load": True, "at": [-0.4, 5.7, -1.1]},
                           move("WeaponMagazine", 2.481, 2.609, closes=True)],
                 "points": {"WeaponMagazine": [0.453, -1.133, 2.081]}},
    # its cylinder taken by the same spot as the Western's, not by the middle of its whole mesh
    "05221E": {"steps": WESTERN, "points": {"WeaponMagazine": [0.453, -1.133, 2.081]}},
    "01A5BE": {"steps": [move("WeaponExtra1", 0.71, 0.90), eject("WeaponMagazineChild1", 0.94, 1.46), insert("WeaponMagazineChild1", 1.82, 2.30),
                         move("WeaponExtra1", 2.59, 2.75, closes=True)],
               "drop": ["WeaponMagazineChild2", "WeaponMagazineChild3", "WeaponMagazineChild5"]},
    # a new string, then the ball is pulled out on it and let go
    "00A6C0": {"steps": [{"kind": "insert", "driver": "", "t0": 0.46, "t1": 0.75, "load": True, "at": [-1.8, 0.0, 3.1]},
                         move("WeaponMagazineChild1", 0.78, 0.98), move("WeaponMagazineChild1", 0.98, 1.14, closes=True)]},
    "007BC6": {"steps": [move("WeaponExtra3", 0.94, 1.07), eject("WeaponMagazine", 1.00, 1.50), insert("WeaponMagazine", 1.80, 2.76),
                         move("WeaponExtra3", 2.88, 3.20, closes=True)]},
    "000D92": {"steps": [eject("WeaponMagazine", 0.94, 1.33), insert("WeaponMagazine", 1.33, 1.65), move("WeaponBolt", 2.14, 2.33),
                         move("WeaponBolt", 2.56, 2.75, closes=True, springs=True)]},
})
# guns of the same plugin with the same reload: the paintball colors, the fireworks, a developer's copy of the lever gun
ALSO_FOR = {"02C8B0": ["02F835"], "000D92": ["000D95", "000D96", "000D97", "000D98", "000D99", "000D9A"],
            "000D7B": ["000A96", "000A97", "000A98", "000A99", "000A9A", "000A9B", "000D27", "000D28", "000D29", "000D2A", "000D81"]}
# guns whose old magazine a fresh one knocks out (an AK's paddle release)
MAG_FLICKS = ("033B60",)

# guns whose magazines are ejected and seated by the magazine reload: one no table knows is a mod's, and is measured
MAGAZINES = ("0000463F", "00004822", "00024F55", "0004F46A", "000DC8E7", "000DF42E", "0014831C", "0015B043", "02BBF5", "033B60", "025FC4")

# guns whose steps are right, but whose bolt or slide a spring closes
SPRINGS = ("00004822", "000DC8E7", "00024F55", "0015B043")

# single-action revolvers, whose hammer is cocked by hand after each shot: its part, and the sound of the game's own
# cocking animation (WPNBoltChargeReady.hkx)
HAMMERS = {"000CE97D": ("WeaponExtra1", "WPNPistolFortyFourReloadCharge"), "0014831B": ("WeaponExtra1", "WPNHandmadePistolRevolverReloadCharge"),
           "0415B3": ("WeaponExtra1", "WPNPistolFortyFourReloadCharge"), "05221E": ("WeaponExtra1", "WPNPistolFortyFourReloadCharge")}
# when in the animation the hammer is cocked and when it is down, for those whose steps don't move it
HAMMER_TIMES = {"000CE97D": [0.387, 0.642], "0415B3": [0.393, 0.653], "05221E": [0.391, 0.649]}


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
        if "Idle" in sound or sound.endswith("ReloadStart"):
            continue
        fit = next((f for end, f in fits.items() if sound.endswith(end)), None)
        among = [s for s in steps if fit and fit(s)] or steps
        s = min(among, key=lambda s: max(s["t0"] - t, t - s["t1"], 0.0))
        at = min(max((t - s["t0"]) / (s["t1"] - s["t0"]), 0.0), 1.0)
        if s["kind"] == "insert":
            at = max(at, 0.95)  # as it seats
        # once each: a lever gun's five rounds go in as one
        if any(x["sound"] == sound for x in s.get("sounds", [])):
            continue
        s.setdefault("sounds", []).append({"at": round(at, 3), "sound": sound})
    for s in steps:
        s.get("sounds", []).sort(key=lambda x: x["at"])
    script["steps"] = steps


def show(name, script):
    print(name)
    for s in script["steps"]:
        length = sum(math.dist(a, b) for a, b in zip(s["path"], s["path"][1:]))
        flags = " ".join(f for f in ("closes", "opens", "springs", "load", "cycles") if s.get(f))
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
    files = [(name[:8], os.path.join(SCRIPTS, name)) for name in sorted(os.listdir(SCRIPTS)) if name.endswith(".json")]
    if os.path.isdir(DLC_SCRIPTS):
        files += [(name.split("_")[0], os.path.join(DLC_SCRIPTS, name)) for name in sorted(os.listdir(DLC_SCRIPTS))]
    for form, path in files:
        name = os.path.basename(path)
        if form not in RECIPES and form not in SPRINGS and form not in HAMMERS and form not in ALSO_FOR and form not in MAGAZINES:
            continue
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
            if form in HAMMER_TIMES:
                script["hammerTimes"] = HAMMER_TIMES[form]
            if any(s.get("opens") and s["driver"] == script["hammer"] for s in script["steps"]):
                raise SystemExit(f"{name}: its hammer can't be what opens it")
        if form in ALSO_FOR:
            script["alsoFor"] = ALSO_FOR[form]
        if form in MAG_FLICKS:
            script["magFlick"] = True
        if form in MAGAZINES:
            script["magazineReload"] = True
        text = json.dumps(script, separators=(",", ":") if '": ' not in raw[:200] else None, ensure_ascii=False, indent=1 if "\n " in raw[:200] else None)
        if "--print" in argv:
            show(name, script)
            continue
        with open(path, "w", encoding="utf-8", newline="") as fh:
            fh.write(text + ("\n" if raw.endswith("\n") else ""))
        print("tuned", name)


if __name__ == "__main__":
    main(sys.argv[1:])
