"""Minimal Fallout 4 NIF reader (20.2.0.7, BS version 130): the node tree, shapes' vertices, connect points."""
import struct
import sys
import numpy as np


class R:
    def __init__(self, data, pos=0):
        self.d, self.p = data, pos

    def u(self, fmt):
        v = struct.unpack_from("<" + fmt, self.d, self.p)
        self.p += struct.calcsize("<" + fmt)
        return v if len(v) > 1 else v[0]

    def sized(self):
        n = self.u("I")
        s = self.d[self.p:self.p + n].decode("cp1252", "replace")
        self.p += n
        return s

    def short(self):
        n = self.u("B")
        s = self.d[self.p:self.p + n].decode("cp1252", "replace").rstrip("\0")
        self.p += n
        return s


def parse(source):
    """The blocks of a NIF, from its path or its bytes."""
    data = source if isinstance(source, (bytes, bytearray)) else open(source, "rb").read()
    nl = data.index(b"\n")
    r = R(data, nl + 1)
    version, endian, user_version, nblocks = r.u("I"), r.u("B"), r.u("I"), r.u("I")
    bsver = r.u("I")
    r.short()  # author
    if bsver > 130:
        r.u("I")
    if bsver < 131:
        r.short()  # process script
    r.short()  # export script
    if bsver >= 103:
        r.short()  # max filepath
    ntypes = r.u("H")
    types = [r.sized() for _ in range(ntypes)]
    block_types = [types[r.u("H") & 0x7FFF] for _ in range(nblocks)]
    sizes = [r.u("I") for _ in range(nblocks)]
    nstrings, _ = r.u("I"), r.u("I")
    strings = [r.sized() for _ in range(nstrings)]
    ngroups = r.u("I")
    r.p += 4 * ngroups
    blocks = []
    for i in range(nblocks):
        start = r.p
        blocks.append(parse_block(block_types[i], R(data, start), strings, bsver))
        r.p = start + sizes[i]
    return blocks


def av_object(r, strings, b):
    idx = r.u("i")
    b["name"] = strings[idx] if idx >= 0 else ""
    b["extra"] = [r.u("i") for _ in range(r.u("I"))]
    r.u("i")  # controller
    r.u("I")  # flags
    b["t"] = np.array(r.u("3f"))
    b["r"] = np.array(r.u("9f")).reshape(3, 3)
    b["s"] = r.u("f")
    r.u("i")  # collision


def half(v):
    return np.frombuffer(struct.pack("<H", v), dtype=np.float16)[0].astype(np.float32)


def parse_block(kind, r, strings, bsver):
    b = {"kind": kind}
    if kind in ("NiNode", "BSFadeNode", "BSLeafAnimNode", "BSOrderedNode", "BSMultiBoundNode", "BSValueNode"):
        av_object(r, strings, b)
        b["children"] = [r.u("i") for _ in range(r.u("I"))]
    elif kind in ("BSTriShape", "BSSubIndexTriShape", "BSMeshLODTriShape"):
        av_object(r, strings, b)
        b["bound"] = r.u("4f")
        r.u("3i")  # skin, shader, alpha
        desc = r.u("Q")
        ntris = r.u("I")
        nverts = r.u("H")
        size = r.u("I")
        stride = (desc & 0xF) * 4
        flags = (desc >> 44) & 0xFFF
        full = bool(flags & 0x400)
        verts = []
        if size and stride:
            base = r.p
            for v in range(nverts):
                p = base + v * stride
                if full:
                    verts.append(struct.unpack_from("<3f", r.d, p))
                else:
                    verts.append(tuple(half(x) for x in struct.unpack_from("<3H", r.d, p)))
        b["verts"] = np.array(verts, dtype=np.float32).reshape(-1, 3)
    elif kind == "BSConnectPoint::Parents":
        r.u("i")  # name
        points = []
        for _ in range(r.u("I")):
            parent, name = r.sized(), r.sized()
            q = r.u("4f")
            t = r.u("3f")
            s = r.u("f")
            points.append((parent, name, q, t, s))
        b["points"] = points
    elif kind == "BSConnectPoint::Children":
        r.u("i")
        r.u("B")
        b["points"] = [r.sized() for _ in range(r.u("I"))]
    return b


def walk(blocks, idx, xf, out, depth=0):
    """Yields (depth, block, world matrix 4x4) with transforms composed down from the root."""
    b = blocks[idx]
    m = np.eye(4)
    if "t" in b:
        m[:3, :3] = b["r"] * b["s"]  # row-major, applied as R * v (checked in game: the laser rifle's latch, turned 30 degrees)
        m[:3, 3] = b["t"]
    world = xf @ m
    out.append((depth, idx, b, world))
    for c in b.get("children", []):
        if c >= 0:
            walk(blocks, c, world, out, depth + 1)


def report(path):
    blocks = parse(path)
    print("==", path.split("\\")[-1])
    for b in blocks:
        if "points" in b:
            print("  ", b["kind"], b["points"])
    out = []
    walk(blocks, 0, np.eye(4), out)
    for depth, idx, b, world in out:
        line = "  " * depth + f"{b['kind']} '{b.get('name', '')}' t={np.round(b.get('t', np.zeros(3)), 2)}"
        if "verts" in b and len(b["verts"]):
            v = b["verts"]
            lo, hi = v.min(0), v.max(0)
            # the long axis: the principal axis of the vertices, and the ends along it (in the shape's own frame)
            c = v.mean(0)
            _, _, vt = np.linalg.svd(v - c, full_matrices=False)
            axis = vt[0]
            proj = (v - c) @ axis
            a, z = c + axis * proj.min(), c + axis * proj.max()
            line += f" verts={len(v)} min={np.round(lo, 2)} max={np.round(hi, 2)} axis={np.round(axis, 2)} ends={np.round(a, 2)} / {np.round(z, 2)}"
        print(line)


if __name__ == "__main__":
    for p in sys.argv[1:]:
        report(p)
