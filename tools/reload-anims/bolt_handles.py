"""
Puts a bolt-action gun's bolt grab point on its bolt handle's knob, measured from the gun's mesh, and redraws its reload
script's bolt steps along it.

build_reloads.py takes a part's grab point from the middle of its bounds, which for a turning bolt is on the bolt's body,
a hand's length in front of the handle: the player would reach for the wrong spot and turn it the wrong way. A bolt that
turns (it lifts before it slides) is taken by its knob: the bolt's vertices farthest from the axis it turns about.

    python -I tools/reload-anims/bolt_handles.py <script-filter> <mesh> [--ba2 <archive>] [--scripts <folder>] [--print]

<mesh> is the .nif in the archive that holds the gun's WeaponBolt node with its shapes (Meshes\\Weapons\\HuntingRifle\\
HuntingRifleReceiver_1.nif), or a loose .nif file. The archive defaults to FO4VR's "Fallout4 - Meshes.ba2" under
FO4VR_DATA (else the Steam default). Writes the script's parts.WeaponBolt.point and the path of each of its WeaponBolt
steps.

Measured so far:
    Hunting Rifle      Meshes\\Weapons\\HuntingRifle\\HuntingRifleReceiver_1.nif
    Pipe Bolt-Action   Meshes\\Weapons\\HandMade\\Recievers\\PipeRifleBoltAction.nif
"""
import json
import math
import os
import sys
import zlib

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "magazines"))
import ba2  # noqa: E402
import nif  # noqa: E402

ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
SCRIPTS = os.path.join(ROOT, "data", "mod", "F4SE", "Plugins", "VReload", "Reloads")
DATA = os.environ.get("FO4VR_DATA", r"C:\Program Files (x86)\Steam\steamapps\common\Fallout 4 VR\Data")
# the knob: the bolt's vertices at least this share of the farthest one's distance from the axis
KNOB = 0.85
# a bolt counts as turning past this (degrees)
TURNS = 30.0


def read_mesh(mesh, archive):
    if os.path.isfile(mesh):
        return open(mesh, "rb").read()
    with open(archive, "rb") as fh:
        for name, (_, _, _, _, offset, packed, unpacked, _) in ba2.read_index(archive):
            if name.lower() == mesh.lower():
                fh.seek(offset)
                data = fh.read(packed or unpacked)
                return zlib.decompress(data) if packed else data
    raise SystemExit(f"{mesh} isn't in {archive}")


def bolt_vertices(data):
    """The WeaponBolt node's shapes' vertices, in the node's own space."""
    out = []
    nif.walk(nif.parse(data), 0, np.eye(4), out)
    bolt = None
    verts = []
    for depth, _, block, world in out:
        if bolt is not None and depth <= bolt[0]:
            break
        if block.get("name") == "WeaponBolt":
            bolt = (depth, world)
            continue
        if bolt is not None and "verts" in block and len(block["verts"]):
            verts.append(block["verts"] @ world[:3, :3].T + world[:3, 3])
    if bolt is None or not verts:
        raise SystemExit("no WeaponBolt node with shapes in the mesh")
    inverse = np.linalg.inv(bolt[1])
    v = np.vstack(verts)
    return v @ inverse[:3, :3].T + inverse[:3, 3]


def rows(key):
    return [key[4:7], key[7:10], key[10:13]]


def apply(key, point):
    """A point in the part's space to the weapon's, through a recorded key (the game's rows, stored transposed)."""
    r = rows(key)
    return [key[1 + i] + r[0][i] * point[0] + r[1][i] * point[1] + r[2][i] * point[2] for i in range(3)]


def turn(key, rest):
    """The angle (degrees) and axis (in the part's space) the key is turned by from rest."""
    a = np.array(rows(rest)).T
    b = np.array(rows(key)).T
    m = a.T @ b
    angle = math.degrees(math.acos(max(-1.0, min(1.0, (np.trace(m) - 1) / 2))))
    axis = np.array([m[2][1] - m[1][2], m[0][2] - m[2][0], m[1][0] - m[0][1]])
    n = np.linalg.norm(axis)
    return angle, (axis / n if n > 1e-6 else None)


def key_at(keys, t):
    best = keys[0]
    for k in keys:
        if k[0] <= t + 1e-6:
            best = k
        else:
            break
    return best


def main(argv):
    show = "--print" in argv
    argv = [a for a in argv if a != "--print"]
    archive = os.path.join(DATA, "Fallout4 - Meshes.ba2")
    if "--ba2" in argv:
        i = argv.index("--ba2")
        archive = argv[i + 1]
        del argv[i:i + 2]
    scripts = SCRIPTS
    if "--scripts" in argv:
        i = argv.index("--scripts")
        scripts = argv[i + 1]
        del argv[i:i + 2]
    if len(argv) != 2:
        raise SystemExit(__doc__)
    flt, mesh = argv[0].lower(), argv[1]
    names = [n for n in sorted(os.listdir(scripts)) if n.endswith(".json") and flt in n.lower()]
    if len(names) != 1:
        raise SystemExit(f"'{flt}' matches {len(names)} scripts: {names}")
    path = os.path.join(scripts, names[0])
    with open(path, encoding="utf-8") as fh:
        script = json.load(fh)
    keys = script["parts"]["WeaponBolt"]["keys"]
    angle, axis = max((turn(k, keys[0]) for k in keys), key=lambda a: a[0])
    if angle < TURNS or axis is None:
        raise SystemExit(f"{script['gun']}'s bolt turns {angle:.0f} degrees: not a turning bolt, its grab point stays")
    v = bolt_vertices(read_mesh(mesh, archive))
    off_axis = np.linalg.norm(v - np.outer(v @ axis, axis), axis=1)
    knob = v[off_axis >= KNOB * off_axis.max()].mean(axis=0)
    point = [round(float(x), 3) for x in knob]
    print(f"{script['gun']}: the bolt turns {angle:.0f} degrees about {np.round(axis, 2)}; knob {point} "
          f"({off_axis.max():.1f} from the axis), was {script['parts']['WeaponBolt']['point']}")
    script["parts"]["WeaponBolt"]["point"] = point
    for step in script["steps"]:
        if step["driver"] != "WeaponBolt":
            continue
        times = [step["t0"]] + [k[0] for k in keys if step["t0"] < k[0] <= step["t1"] + 1e-6]
        step["path"] = [[round(x, 2) for x in apply(key_at(keys, t), point)] for t in times]
        length = sum(math.dist(a, b) for a, b in zip(step["path"], step["path"][1:]))
        print(f"   {step['t0']:5.2f}-{step['t1']:5.2f}s  {len(step['path'])} points, {length:.1f} long: "
              f"{step['path'][0]} -> {step['path'][-1]}")
    if not show:
        with open(path, "w", encoding="utf-8") as fh:
            json.dump(script, fh, separators=(",", ":"))


if __name__ == "__main__":
    main(sys.argv[1:])
