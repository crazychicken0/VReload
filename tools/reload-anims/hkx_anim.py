"""
Reads Fallout 4's Havok 2014 (64-bit packfile) animations and skeletons, with no Havok SDK: the skeleton's bones and
reference pose, and a spline-compressed animation's tracks, decompressed to each bone's pose at each frame.

    python hkx_anim.py <skeleton.hkx> <animation.hkx> [bone ...]     # prints the bones' model-space poses per frame

Used by hand_holds.py to find where the first-person reload animations put the hands against the gun.
"""
import math
import struct
import sys

MAGIC = (0x57E0E057, 0x10C0C010)


class Packfile:
    def __init__(self, path):
        with open(path, "rb") as f:
            self.raw = f.read()
        m0, m1, _tag, version = struct.unpack_from("<IIII", self.raw, 0)
        if (m0, m1) != MAGIC:
            raise ValueError(f"{path}: not a Havok packfile")
        self.version = version
        (self.num_sections,) = struct.unpack_from("<i", self.raw, 20)
        offset = 64
        if version >= 11:
            (pred,) = struct.unpack_from("<h", self.raw, 60)
            (pad,) = struct.unpack_from("<h", self.raw, 62)
            if pred != -1:
                offset += pad
        self.sections = []
        for _ in range(self.num_sections):
            tag = self.raw[offset:offset + 20].split(b"\0")[0].decode()
            start, local, glob, virt, exports, imports, end = struct.unpack_from("<7I", self.raw, offset + 20)
            self.sections.append({"tag": tag, "start": start, "local": local, "global": glob, "virtual": virt, "exports": exports, "end": end})
            offset += 48 + (16 if version >= 11 else 0)
        names = next(s for s in self.sections if s["tag"] == "__classnames__")
        data = next(i for i, s in enumerate(self.sections) if s["tag"] == "__data__")
        self.data_index = data
        d = self.sections[data]
        base = d["start"]
        # pointers in the data section: local (to itself) and global (to any section) fixups
        self.pointers = {}
        for p in range(base + d["local"], base + d["global"], 8):
            src, dst = struct.unpack_from("<ii", self.raw, p)
            if src != -1:
                self.pointers[base + src] = base + dst
        for p in range(base + d["global"], base + d["virtual"], 12):
            src, sec, dst = struct.unpack_from("<iii", self.raw, p)
            if src != -1:
                self.pointers[base + src] = self.sections[sec]["start"] + dst
        # objects by class: virtual fixups name each object's class
        self.objects = []
        for p in range(base + d["virtual"], min(base + d["exports"], len(self.raw)) - 11, 12):
            src, sec, name = struct.unpack_from("<iii", self.raw, p)
            if src == -1:
                continue
            at = self.sections[sec]["start"] + name
            cls = self.raw[at:self.raw.index(b"\0", at)].decode()
            self.objects.append((cls, base + src))

    def find(self, cls):
        return [o for c, o in self.objects if c == cls]

    def u8(self, at): return self.raw[at]
    def i16(self, at): return struct.unpack_from("<h", self.raw, at)[0]
    def i32(self, at): return struct.unpack_from("<i", self.raw, at)[0]
    def f32(self, at): return struct.unpack_from("<f", self.raw, at)[0]

    def ptr(self, at):
        return self.pointers.get(at)

    def string(self, at):
        p = self.ptr(at)
        if p is None:
            return ""
        return self.raw[p:self.raw.index(b"\0", p)].decode("utf-8", "replace")

    def array(self, at):
        """An hkArray at the address: (where its items are, how many)."""
        return self.ptr(at), self.i32(at + 8)


def load_skeleton(path):
    pf = Packfile(path)
    sk = pf.find("hkaSkeleton")[0]
    parents_at, count = pf.array(sk + 24)
    parents = [pf.i16(parents_at + 2 * i) for i in range(count)]
    bones_at, nb = pf.array(sk + 40)
    names = [pf.string(bones_at + 16 * i) for i in range(nb)]
    pose_at, npose = pf.array(sk + 56)
    pose = []
    for i in range(npose):
        v = struct.unpack_from("<12f", pf.raw, pose_at + 48 * i)
        pose.append((v[0:3], v[4:8], v[8:11]))
    return {"names": names, "parents": parents, "pose": pose}


# --- spline decompression -------------------------------------------------------------------------------------------

ROT_ALIGN = {0: 4, 1: 1, 2: 2, 3: 1, 4: 2, 5: 4}
ROT_SIZE = {0: 4, 1: 5, 2: 6, 3: 3, 4: 2, 5: 16}


class Reader:
    def __init__(self, raw, at):
        self.raw, self.at = raw, at

    def align(self, n):
        self.at = (self.at + n - 1) // n * n

    def take(self, n):
        b = self.raw[self.at:self.at + n]
        self.at += n
        return b

    def u8(self): return self.take(1)[0]
    def u16(self): return struct.unpack("<H", self.take(2))[0]
    def f32(self): return struct.unpack("<f", self.take(4))[0]


def read_quat(r, kind):
    if kind == 2:  # THREECOMP48
        x, y, z = struct.unpack("<3H", r.take(6))
        shift = ((y >> 14) & 2) | ((x >> 15) & 1)
        neg = (z >> 15) != 0
        f = 0.000043161
        c = [((v & 0x7FFF) - 0x3FFF) * f for v in (x, y, z)]
    elif kind == 1:  # THREECOMP40
        v = int.from_bytes(r.take(5), "little")
        f = 0.000345436
        c = [(((v >> (12 * i)) & 0xFFF) - 2047) * f for i in range(3)]
        shift = (v >> 36) & 3
        neg = ((v >> 38) & 1) != 0
    elif kind == 5:
        return list(struct.unpack("<4f", r.take(16)))
    elif kind == 0:  # POLAR32
        return read_polar32(struct.unpack("<I", r.take(4))[0])
    else:
        raise NotImplementedError(f"rotation quantization {kind}")
    w = math.sqrt(max(0.0, 1.0 - sum(x * x for x in c)))
    if neg:
        w = -w
    q, k = [0.0] * 4, 0
    for i in range(4):
        if i == shift:
            q[i] = w
        else:
            q[i] = c[k]
            k += 1
    return q


def read_polar32(cVal):
    # Havok's 32-bit polar quaternion
    rMask = (1 << 10) - 1
    rFrac = 1.0 / rMask
    phiFrac = (math.pi / 4) / 511.0
    R = float((cVal >> 18) & rMask) * rFrac
    R = 1.0 - (R * R)
    phiTheta = float(cVal & 0x3FFFF)
    phi = math.floor(math.sqrt(phiTheta))
    theta = 0.0
    if phi > 0.0:
        theta = (math.pi / 4) * (phiTheta - (phi * phi)) / phi
        phi = phiFrac * phi
    magnitude = math.sqrt(1.0 - R * R)
    q = [math.sin(phi) * math.cos(theta) * magnitude, math.sin(phi) * math.sin(theta) * magnitude, math.cos(phi) * magnitude, R]
    for i, bit in enumerate((28, 29, 30, 31)):
        if cVal & (1 << bit):
            q[i] = -q[i]
    return q


def knot_span(degree, value, cpoints, knots):
    if value >= knots[cpoints]:
        return cpoints - 1
    low, high = degree, cpoints
    mid = (low + high) // 2
    while value < knots[mid] or value >= knots[mid + 1]:
        if value < knots[mid]:
            high = mid
        else:
            low = mid
        mid = (low + high) // 2
    return mid


def bspline(span, degree, t, knots, points):
    n = [0.0] * (degree + 1)
    left = [0.0] * (degree + 1)
    right = [0.0] * (degree + 1)
    n[0] = 1.0
    for i in range(1, degree + 1):
        left[i] = t - knots[span + 1 - i]
        right[i] = knots[span + i] - t
        saved = 0.0
        for r in range(i):
            d = right[r + 1] + left[i - r]
            temp = n[r] / d if d else 0.0
            n[r] = saved + right[r + 1] * temp
            saved = left[i - r] * temp
        n[i] = saved
    dim = len(points[0])
    out = [0.0] * dim
    for r in range(degree + 1):
        p = points[span - degree + r]
        for j in range(dim):
            out[j] += n[r] * p[j]
    return out


def read_vector(r, types, quant, default):
    """A position or scale: a spline (its knots, degree, control points), static values, or the default."""
    if types & 0xF0:
        items = r.u16()
        degree = r.u8()
        knots = list(r.take(items + degree + 2))
        r.align(4)
        lo, hi, static = [0.0] * 3, [0.0] * 3, list(default)
        for i in range(3):
            if types & (0x10 << i):
                lo[i], hi[i] = r.f32(), r.f32()
            elif types & (0x1 << i):
                static[i] = r.f32()
        points = []
        for _ in range(items + 1):
            p = list(static)
            for i in range(3):
                if types & (0x10 << i):
                    if quant == 0:
                        q = r.u8() / 255.0
                    else:
                        r.align(2)
                        q = r.u16() / 65535.0
                    p[i] = lo[i] + (hi[i] - lo[i]) * q
            points.append(p)
        r.align(4)
        return ("spline", degree, knots, points)
    value = list(default)
    for i in range(3):
        if types & (0x1 << i):
            value[i] = r.f32()
    r.align(4)
    return ("static", value)


def read_rotation(r, types, quant):
    if types & 0xF0:
        items = r.u16()
        degree = r.u8()
        knots = list(r.take(items + degree + 2))
        r.align(ROT_ALIGN[quant])
        points = [read_quat(r, quant) for _ in range(items + 1)]
        r.align(4)
        return ("spline", degree, knots, points)
    if types & 0x0F:
        r.align(ROT_ALIGN[quant])
        q = read_quat(r, quant)
        r.align(4)
        return ("static", q)
    return ("static", [0.0, 0.0, 0.0, 1.0])


def evaluate(track, t):
    if track[0] == "static":
        return track[1]
    _, degree, knots, points = track
    span = knot_span(degree, t, len(points), knots)
    return bspline(span, degree, t, knots, points)


def normalize(q):
    n = math.sqrt(sum(x * x for x in q)) or 1.0
    return [x / n for x in q]


def load_animation(path):
    pf = Packfile(path)
    a = pf.find("hkaSplineCompressedAnimation")[0]
    duration = pf.f32(a + 20)
    tracks = pf.i32(a + 24)
    floats = pf.i32(a + 28)
    frames = pf.i32(a + 56)
    blocks = pf.i32(a + 60)
    per_block = pf.i32(a + 64)
    block_duration = pf.f32(a + 72)
    frame_duration = pf.f32(a + 80)
    offsets_at, nofs = pf.array(a + 88)
    block_offsets = [pf.i32(offsets_at + 4 * i) for i in range(nofs)]
    data_at, data_size = pf.array(a + 152)
    # annotations: the events (a track per bone, names on the first)
    events = []
    ann_at, nann = pf.array(a + 40)
    for i in range(nann):
        arr, n = pf.array(ann_at + 24 * i + 8)
        for k in range(n):
            events.append((round(pf.f32(arr + 16 * k), 3), pf.string(arr + 16 * k + 8)))
    binding = pf.find("hkaAnimationBinding")[0]
    map_at, nmap = pf.array(binding + 32)
    to_bone = [pf.i16(map_at + 2 * i) for i in range(nmap)]

    decoded = []
    for b in range(blocks):
        r = Reader(pf.raw, data_at + block_offsets[b])
        masks = [tuple(r.take(4)) for _ in range(tracks)]
        r.align(4)
        block = []
        for qt, pt, rt, st in masks:
            pos = read_vector(r, pt, qt & 3, [0.0, 0.0, 0.0])
            rot = read_rotation(r, rt, (qt >> 2) & 0xF)
            scl = read_vector(r, st, (qt >> 6) & 3, [1.0, 1.0, 1.0])
            block.append((pos, rot, scl))
        end = data_at + (block_offsets[b + 1] if b + 1 < blocks else data_size)
        # the float tracks follow; the transform tracks must end within the block
        if r.at > end:
            raise ValueError(f"block {b} overran by {r.at - end} bytes")
        decoded.append((block, end - r.at))
    return {"duration": duration, "frames": frames, "tracks": tracks, "floats": floats, "blocks": blocks, "per_block": per_block,
            "block_duration": block_duration, "frame_duration": frame_duration, "decoded": decoded, "to_bone": to_bone, "events": events}


def sample(anim, t):
    """Each track's (translation, rotation xyzw) at time t."""
    b = min(int(t / anim["block_duration"]) if anim["block_duration"] else 0, anim["blocks"] - 1)
    local = (t - b * anim["block_duration"]) / anim["frame_duration"]
    block, _ = anim["decoded"][b]
    return [(evaluate(p, local), normalize(evaluate(q, local))) for p, q, _ in block]


# --- poses ----------------------------------------------------------------------------------------------------------

def q_mul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return [aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx, aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz]


def q_rotate(q, v):
    x, y, z, w = q
    qv = [x, y, z]
    t = [2 * (qv[1] * v[2] - qv[2] * v[1]), 2 * (qv[2] * v[0] - qv[0] * v[2]), 2 * (qv[0] * v[1] - qv[1] * v[0])]
    return [v[0] + w * t[0] + (qv[1] * t[2] - qv[2] * t[1]), v[1] + w * t[1] + (qv[2] * t[0] - qv[0] * t[2]), v[2] + w * t[2] + (qv[0] * t[1] - qv[1] * t[0])]


def q_conj(q):
    return [-q[0], -q[1], -q[2], q[3]]


def model_pose(skeleton, anim, t):
    """Every bone's model-space (translation, rotation) at time t: the animated tracks over the reference pose."""
    local = [(list(p), list(q)) for p, q, _ in skeleton["pose"]]
    for track, (p, q) in enumerate(sample(anim, t)):
        bone = anim["to_bone"][track] if track < len(anim["to_bone"]) else track
        if 0 <= bone < len(local):
            local[bone] = (p, q)
    world = [None] * len(local)
    for i, (p, q) in enumerate(local):
        parent = skeleton["parents"][i]
        if parent < 0:
            world[i] = (p, q)
        else:
            pp, pq = world[parent]
            world[i] = ([pp[j] + v for j, v in enumerate(q_rotate(pq, p))], q_mul(pq, q))
    return world


def relative(world, of, to):
    """The pose of bone `of` in bone `to`'s space."""
    (op, oq), (tp, tq) = world[of], world[to]
    inv = q_conj(tq)
    return q_rotate(inv, [op[j] - tp[j] for j in range(3)]), q_mul(inv, oq)


def main(argv):
    sk = load_skeleton(argv[0])
    anim = load_animation(argv[1])
    print(f"{anim['tracks']} tracks, {anim['floats']} float tracks, {anim['frames']} frames, {anim['blocks']} blocks, {anim['duration']:.3f} s")
    for b, (_, left) in enumerate(anim["decoded"]):
        print(f"  block {b}: {left} bytes after the transform tracks")
    print("events:", anim["events"])
    bones = argv[2:] or ["LArm_Hand", "WeaponMagazine"]
    idx = {n: i for i, n in enumerate(sk["names"])}
    weapon = idx["Weapon"]
    t = 0.0
    while t <= anim["duration"] + 1e-6:
        world = model_pose(sk, anim, t)
        parts = []
        for name in bones:
            p, q = relative(world, idx[name], weapon)
            parts.append(f"{name} ({p[0]:6.2f},{p[1]:6.2f},{p[2]:6.2f}) q({q[0]:5.2f},{q[1]:5.2f},{q[2]:5.2f},{q[3]:5.2f})")
        print(f"{t:5.2f}  " + "  ".join(parts))
        t += 0.1


if __name__ == "__main__":
    main(sys.argv[1:])
