"""
Builds VReload Loading Tips.esp: tips on reloading as loading screens of their own, as the game's DLCs add theirs.

    python build_tips.py <Fallout 4 VR Data folder>

Each is a new LSCR record with the model and camera of one of the game's screens. A GetRandomPercent condition is what
lets it be seen: the game shows the screens whose conditions hold before the many general ones without any.
"""
import os
import struct
import sys
import zlib

# The chance each tip has to be among a load's candidates, of which the game shows one first: with twelve tips, about one
# load in four starts with one where no other conditioned screen qualifies. The game's own have up to 20.
PERCENT = 2.5
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "data", "fomod", "tips", "VReload Loading Tips.esp")

# the tip, and the screen in Fallout4.esm whose model it has. The order gives the form IDs: add new ones at the end
TIPS = [
    ("ExtendedMagazine", "It's difficult to reload while panicked. An extended magazine could save your life!", "Weapons25Automatic"),
    ("Cover", "Reload behind cover. Super mutants rarely wait their turn.", "CreatureSuperMutant"),
    ("Rack", "Reloading before the gun is empty means you won't have to rack it.", "Weapons1610mm"),
    ("Practice", "Practice reloading somewhere safe. A deathclaw is a poor instructor.", "CreatureDeathclaw"),
    ("LaserLatch", "The latch on a laser rifle doesn't need a gentle touch. Slap it!", "Weapons17LaserWeapons"),
    ("VaultTec", "Vault-Tec reminds you: the magazine goes in the gun before the shooting starts.", "Weapons27Pistols"),
    ("WarNeverChanges", "War never changes. Magazines, however, must be changed regularly.", "MagazineGunsAndBullets"),
    # a nod to Habie147, whose bounty started the mod: his name for a fusion cell
    ("Marshmallow", "The yellow marshmallow is a fusion cell. Do not eat it. It goes in the laser rifle.", "Weapons17LaserWeapons"),
    # the sound alerts of his streams, word for word
    ("RightUp", "That's going right up my @$$", "Weapons1610mm"),
    ("Wiggle", "Git wiggled on", "Weapons25Automatic"),
    ("PowerArmor", "He is 3.5 metric tons of raw sexual aggression", "Armor03PowerArmor8X01"),
    ("BigRedButton", "Legalize nuclear bombs", "Weapons22FatMan"),
]


def subrecords(data):
    at = 0
    while at < len(data):
        size = struct.unpack("<H", data[at + 4:at + 6])[0]
        yield data[at:at + 4], data[at + 6:at + 6 + size]
        at += 6 + size


def loading_screens(plugin):
    """Its LSCR records by editor ID: the form version and the subrecords."""
    with open(plugin, "rb") as f:
        header = f.read(24)
        f.seek(24 + struct.unpack("<I", header[4:8])[0])
        while True:
            group = f.read(24)
            size = struct.unpack("<I", group[4:8])[0]
            if group[8:12] == b"LSCR":
                break
            f.seek(size - 24, 1)
        data = f.read(size - 24)
    screens, at = {}, 0
    while at < len(data):
        size, flags = struct.unpack("<II", data[at + 4:at + 12])
        version = struct.unpack("<H", data[at + 20:at + 22])[0]
        body = data[at + 24:at + 24 + size]
        if flags & 0x40000:
            body = zlib.decompress(body[4:])
        fields = list(subrecords(body))
        screens[dict(fields)[b"EDID"][:-1].decode()] = (version, fields)
        at += 24 + size
    return screens


def sub(kind, data):
    return kind + struct.pack("<H", len(data)) + data


def record(kind, form, version, body):
    return kind + struct.pack("<IIIIHH", len(body), 0, form, 0, version, 0) + body


def main():
    screens = loading_screens(os.path.join(sys.argv[1], "Fallout4.esm"))
    # GetRandomPercent (function 77) <= PERCENT, on the player as the game's own have it
    condition = struct.pack("<B3xfH2xIIIIi", 0xA0, PERCENT, 77, 0, 0, 0, 0, -1)
    records = b""
    for i, (name, text, model) in enumerate(TIPS):
        version, fields = screens[model]
        body = sub(b"EDID", f"VReload_Tip{name}\0".encode()) + sub(b"DESC", text.encode("ascii") + b"\0") + sub(b"CTDA", condition)
        body += b"".join(sub(k, v) for k, v in fields if k not in (b"EDID", b"DESC", b"CTDA", b"CIS1", b"CIS2"))
        records += record(b"LSCR", 0x01000800 + i, version, body)
    group = b"GRUP" + struct.pack("<I4sIII", len(records) + 24, b"LSCR", 0, 0, 0) + records
    header = sub(b"HEDR", struct.pack("<fII", 0.95, len(TIPS) + 1, 0x800 + len(TIPS))) + sub(b"CNAM", b"CrazyChicken\0")
    header += sub(b"MAST", b"Fallout4.esm\0") + sub(b"DATA", bytes(8))
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "wb") as f:
        f.write(record(b"TES4", 0, 131, header) + group)
    print(f"{len(TIPS)} tips, {os.path.getsize(OUT)} bytes: {os.path.normpath(OUT)}")


if __name__ == "__main__":
    main()
