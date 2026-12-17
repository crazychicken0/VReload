"""
Lists, or extracts, files in a Fallout 4 / Fallout 4 VR general (GNRL) .ba2 archive.

    python ba2_list.py <archive.ba2> [substring]            # names that contain the text
    python ba2_list.py <archive.ba2> <name> --out <folder>  # extracts the files whose names contain the text
"""
import os
import struct
import sys
import zlib


def read(path):
    with open(path, "rb") as f:
        magic, version, kind, count, names_offset = struct.unpack("<4sI4sIQ", f.read(24))
        if magic != b"BTDX" or kind != b"GNRL":
            raise SystemExit(f"{path}: not a general BA2 ({magic}, {kind})")
        if version >= 2:
            f.read(8)
        entries = []
        for _ in range(count):
            _hash, _ext, _dir, _flags, offset, packed, size, _pad = struct.unpack("<I4sIIQIII", f.read(36))
            entries.append((offset, packed, size))
        f.seek(names_offset)
        names = []
        for _ in range(count):
            (length,) = struct.unpack("<H", f.read(2))
            names.append(f.read(length).decode("utf-8", "replace"))
    return list(zip(names, entries))


def main(argv):
    path = argv[0]
    text = argv[1].lower() if len(argv) > 1 else ""
    out = argv[argv.index("--out") + 1] if "--out" in argv else None
    files = [(n, e) for n, e in read(path) if text in n.lower()]
    if not out:
        for n, (_, packed, size) in files:
            print(f"{size:9d} {n}")
        return
    with open(path, "rb") as f:
        for n, (offset, packed, size) in files:
            f.seek(offset)
            data = f.read(packed or size)
            if packed:
                data = zlib.decompress(data)
            target = os.path.join(out, n.replace("\\", os.sep))
            os.makedirs(os.path.dirname(target), exist_ok=True)
            with open(target, "wb") as w:
                w.write(data)
            print(f"extracted {n}")


if __name__ == "__main__":
    main(sys.argv[1:])
