"""Minimal reader for Fallout 4 GNRL .ba2 archives: list and extract files."""
import struct
import sys
import zlib
import os


def read_index(path):
    with open(path, "rb") as f:
        magic, version, kind, count, names_offset = struct.unpack("<4sI4sIQ", f.read(24))
        assert magic == b"BTDX" and kind == b"GNRL", (magic, kind)
        records = [struct.unpack("<I4sIIQIII", f.read(36)) for _ in range(count)]
        f.seek(names_offset)
        names = []
        for _ in range(count):
            (length,) = struct.unpack("<H", f.read(2))
            names.append(f.read(length).decode("cp1252"))
    return list(zip(names, records))


def extract(path, wanted, out_dir):
    index = read_index(path)
    wanted = [w.lower() for w in wanted]
    with open(path, "rb") as f:
        for name, (_, _, _, _, offset, packed, unpacked, _) in index:
            if not any(w in name.lower() for w in wanted):
                continue
            f.seek(offset)
            data = f.read(packed or unpacked)
            if packed:
                data = zlib.decompress(data)
            dest = os.path.join(out_dir, name.replace("\\", os.sep))
            os.makedirs(os.path.dirname(dest), exist_ok=True)
            with open(dest, "wb") as o:
                o.write(data)
            print("extracted", name)


if __name__ == "__main__":
    if sys.argv[1] == "list":
        for name, _ in read_index(sys.argv[2]):
            if all(t.lower() in name.lower() for t in sys.argv[3:]):
                print(name)
    elif sys.argv[1] == "extract":
        extract(sys.argv[2], sys.argv[4:], sys.argv[3])
