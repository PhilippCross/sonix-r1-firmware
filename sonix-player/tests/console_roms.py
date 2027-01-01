#!/usr/bin/env python3
"""Cartridges of the tests' own: console_roms.py nes|md|snes OUT

The landscape of gb_rom.py and a ball that goes where the cross says; B is a beep where
that takes no more than a register or two. Nothing in them is anybody else's.
"""
import math
import struct
import sys

from PIL import Image, ImageDraw

SKY = [(38, 62, 128), (62, 96, 170), (104, 140, 200), (156, 178, 214), (222, 196, 190), (248, 214, 160)]
OTHER = {"sun": (255, 244, 190), "far": (74, 112, 104), "near": (44, 84, 62), "tree": (18, 40, 34), "ink": (12, 18, 40)}
COLORS = [(0, 0, 0)] + SKY + list(OTHER.values())


def scene(w, h):
    """Points that are numbers into COLORS."""
    im = Image.new("P", (w, h), 1)
    im.putpalette([v for color in COLORS for v in color])
    draw = ImageDraw.Draw(im)
    number = {name: 1 + len(SKY) + i for i, name in enumerate(OTHER)}
    for y in range(h):
        draw.line((0, y, w, y), fill=1 + min(len(SKY) - 1, y * len(SKY) * 5 // (h * 3)))
    draw.ellipse((w * 0.7, h * 0.1, w * 0.7 + 40, h * 0.1 + 40), fill=number["sun"])
    for x in range(w):
        draw.line((x, h * 0.58 + 14 * math.sin(x / 27) + 8 * math.sin(x / 11 + 1), x, h), fill=number["far"])
        draw.line((x, h * 0.74 + 11 * math.sin(x / 36 + 2), x, h), fill=number["near"])
    for x in range(10, w, 34):
        draw.polygon([(x, h - 20), (x + 9, h - 48), (x + 18, h - 20)], fill=number["tree"])
        draw.line((x + 9, h - 20, x + 9, h - 14), fill=number["tree"], width=3)
    draw.rectangle((8, 8, 60, 24), fill=number["sun"])
    draw.text((16, 10), "SONIX", fill=number["ink"])
    return im


def ball():
    im = Image.new("P", (16, 16), 0)
    draw = ImageDraw.Draw(im)
    draw.ellipse((0, 0, 15, 15), fill=1, outline=3)
    draw.line((5, 5, 5, 7), fill=3), draw.line((10, 5, 10, 7), fill=3)
    draw.arc((4, 6, 11, 12), 10, 170, fill=3)
    return im


BALL = [(0, 0, 0), (255, 214, 40), (230, 160, 20), (24, 16, 8)]


class Code:
    def __init__(self, at):
        self.at, self.bytes, self.labels, self.jumps = at, bytearray(), {}, []

    def __call__(self, text):
        self.bytes += bytes.fromhex(text)

    def label(self, name):
        self.labels[name] = len(self.bytes)

    def jump(self, op, name):  # one byte of way
        self(op + "00")
        self.jumps.append((len(self.bytes), name))

    def done(self):
        for at, name in self.jumps:
            way = self.labels[name] - at
            assert -128 <= way < 128, name
            self.bytes[at - 1] = way & 255
        return bytes(self.bytes)


def tiles_of(im, encode, most, first=0):
    """The tiles there are, and which is where, row by row; past `most` the nearest one."""
    known, tiles, where = {}, [], []
    for y in range(0, im.height, 8):
        for x in range(0, im.width, 8):
            one = encode(im, x, y)
            if one not in known:
                if len(tiles) < most:
                    known[one] = len(tiles) + first
                    tiles.append(one)
                else:
                    known[one] = first + min(range(len(tiles)), key=lambda i: sum(bin(a ^ b).count("1") for a, b in zip(tiles[i], one)))
            where.append(known[one])
    return b"".join(tiles), where


def planes(im, x, y, pairs):  # as the NES has two planes, and the SNES four of them
    out = bytearray()
    for pair in range(pairs):
        rows = [[sum((im.getpixel((x + c, y + r)) >> 2 * pair + bit & 1) << 7 - c for c in range(8)) for bit in range(2)] for r in range(8)]
        out += bytes(b for row in rows for b in row) if pairs > 1 else bytes(row[bit] for bit in range(2) for row in rows)
    return bytes(out)


def nes():
    im = scene(256, 240).convert("RGB").convert("L")
    grey = Image.new("P", im.size)
    dither = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]
    grey.putdata([min(3, int(v / 86 + (dither[i // 256 % 4][i % 4] + 0.5) / 16)) for i, v in enumerate(im.tobytes())])
    back, where = tiles_of(grey, lambda i, x, y: planes(i, x, y, 1), 256)
    face, _ = tiles_of(ball(), lambda i, x, y: planes(i, x, y, 1), 256)
    PRG = 0xC000
    c = Code(PRG)
    c("78 d8 a2ff 9a a900 8d0020 8d0120")
    for name in "ab":
        c.label(name)
        c("2c0220")
        c.jump("10", name)
    c("a93f 8d0620 a900 8d0620")
    for value in (0x0F, 0x01, 0x21, 0x30) * 4 + (0x0F, 0x28, 0x17, 0x0F) * 4:
        c("a9%02x 8d0720" % value)
    c("a920 8d0620 a900 8d0620 a900 8500 a9d0 8501 a204 a000")  # 1024 bytes from $d000
    c.label("table")
    c("b100 8d0720 c8")
    c.jump("d0", "table")
    c("e601 ca")
    c.jump("d0", "table")
    c("a9f0")
    c.label("oam")
    c("9d0002 e8")
    c.jump("d0", "oam")
    c("a978 8510 a970 8511 a900 8d0520 8d0520 a90f 8d1540 a990 8d0020 a91e 8d0120")
    c.label("for ever")
    c.jump("f0", "for ever")
    c.jump("d0", "for ever")
    nmi = PRG + len(c.bytes)
    for i, (dx, dy) in enumerate(((0, 0), (8, 0), (0, 8), (8, 8))):
        c("a511 18 69%02x 8d%02x02 a9%02x 8d%02x02 a900 8d%02x02 a510 18 69%02x 8d%02x02" % (dy, 4 * i, i, 4 * i + 1, 4 * i + 2, dx, 4 * i + 3))
    c("a900 8d0320 a902 8d1440 a901 8d1640 a900 8d1640 a208")
    c.label("pad")
    c("ad1640 4a 2612 ca")
    c.jump("d0", "pad")
    for bit, way in ((1, "e610"), (2, "c610"), (4, "e611"), (8, "c611")):
        c("a512 29%02x" % bit)
        c.jump("f0", bit)
        c(way)
        c.label(bit)
    c("a512 2940")
    c.jump("f0", "quiet")
    c("a99f 8d0040 a908 8d0140 a9fd 8d0240 a908 8d0340")
    c.label("quiet")
    c("a900 8d0520 8d0520 40")
    program = bytearray(b"\xff" * 0x4000)
    program[:len(c.bytes)] = c.done()
    program[0x1000:0x1000 + 960], program[0x13C0:0x1400] = bytes(where), bytes(64)
    program[0x3FFA:] = struct.pack("<HHH", nmi, PRG, PRG)
    # The ball's tiles are the first half, the background's the second.
    return b"NES\x1a\x01\x01\0\0" + bytes(8) + bytes(program) + face.ljust(4096, b"\0") + back.ljust(4096, b"\0")


def md():
    def encode(im, x, y):
        return bytes(im.getpixel((x + c, y + r)) << 4 | im.getpixel((x + c + 1, y + r)) for r in range(8) for c in range(0, 8, 2))

    def color(rgb):
        return struct.pack(">H", sum(round(v / 255 * 7) << 1 + 4 * i for i, v in enumerate(rgb)))

    # A sprite's tiles go down first.
    face = b"".join(encode(ball(), x, y) for x in (0, 8) for y in (0, 8))
    back, where = tiles_of(scene(320, 224), encode, 1500, 5)
    tiles = bytes(32) + face + back
    table = b"".join(struct.pack(">H", where[y * 40 + x] if x < 40 and y < 28 else 0) for y in range(32) for x in range(64))
    colors = b"".join(map(color, COLORS)).ljust(32, b"\0") + b"".join(map(color, BALL)).ljust(32, b"\0")
    TILES, TABLE, SHADES = 0x1000, 0x1000 + len(tiles), 0x1000 + len(tiles) + len(table)
    c = Code(0x200)
    c("46fc2700 23fc53454741 00a14000 43f900c00000")
    for value in (0x8004, 0x8104, 0x8230, 0x8407, 0x8578, 0x8700, 0x8A00, 0x8B00, 0x8C81, 0x8D3F, 0x8F02, 0x9001, 0x9100, 0x9200):
        c("33fc%04x00c00004" % value)
    for i, (to, source, size) in enumerate(((0xC0000000, SHADES, 64), (0x40000000, TILES, len(tiles)), (0x40000003, TABLE, len(table)))):
        c("23fc%08x00c00004 41f9%08x 303c%04x" % (to, source, size // 2 - 1))
        c.label(i)
        c("3298")
        c("51c8fffc")
    c("33fc00f000ff0000 33fc011800ff0002")
    c("33fc814400c00004")
    c.label("frame")
    c("3239 00c00004 08010003")
    c.jump("67", "frame")
    c("23fc7000000300c00004 32b900ff0000 32bc0500 32bc2001 32b900ff0002")
    c("13fc004000a10009 13fc004000a10003 4e71 4e71 143900a10003")
    for bit, way in ((0, "537900ff0000"), (1, "527900ff0000"), (2, "537900ff0002"), (3, "527900ff0002")):
        c("0802%04x" % bit)
        c.jump("66", bit + 10)
        c(way)
        c.label(bit + 10)
    c("08020004")
    c.jump("66", "quiet")
    c("13fc008e00c00011 13fc000f00c00011 13fc009000c00011")
    c.jump("60", "over")
    c.label("quiet")
    c("13fc009f00c00011")
    c.label("over")
    c("3239 00c00004 08010003")
    c.jump("66", "over")
    c("6000%04x" % (c.labels["frame"] - len(c.bytes) - 2 & 0xFFFF))
    rom = bytearray(0x20000)
    rom[0:8] = struct.pack(">II", 0xFFFE00, 0x200)
    for at in range(8, 0x100, 4):
        rom[at:at + 4] = struct.pack(">I", 0x200)
    rom[0x100:0x200] = (b"SEGA MEGA DRIVE " + b"(C)SONX 2026.DEC" + b"SONIX TEST".ljust(48) * 2 + b"GM 00000000-00").ljust(0x100)
    rom[0x1A0:0x1B0] = struct.pack(">IIII", 0, len(rom) - 1, 0xFF0000, 0xFFFFFF)
    rom[0x1F0:0x1F3] = b"JUE"
    program = c.done()
    rom[0x200:0x200 + len(program)] = program
    for at, data in ((TILES, tiles), (TABLE, table), (SHADES, colors)):
        rom[at:at + len(data)] = data
    rom[0x18E:0x190] = struct.pack(">H", sum(struct.unpack(">%dH" % ((len(rom) - 0x200) // 2), rom[0x200:])) & 0xFFFF)
    return bytes(rom)


def snes():
    def color(rgb):
        return struct.pack("<H", sum((v >> 3) << 5 * i for i, v in enumerate(rgb)))

    back, where = tiles_of(scene(256, 224), lambda i, x, y: planes(i, x, y, 2), 1000)
    face = ball()
    faces = planes(face, 0, 0, 2) + planes(face, 8, 0, 2) + bytes(32 * 14) + planes(face, 0, 8, 2) + planes(face, 8, 8, 2)  # sixteen of them a row
    table = b"".join(struct.pack("<H", tile) for tile in where).ljust(2048, b"\0")
    colors = b"".join(map(color, COLORS)).ljust(256, b"\0") + b"".join(map(color, BALL))
    data = [("22", colors), ("18", table), ("18", faces)]
    c = Code(0x8000)
    c("78 18 fb c210 e220 a2ff1f 9a a980 8d0021 a900 48 ab")
    for port, value in ((0x01, 0x02), (0x05, 0x01), (0x07, 0x58), (0x0B, 0), (0x0D, 0), (0x0D, 0), (0x0E, 0xFF), (0x0E, 0xFF), (0x15, 0x80), (0x2C, 0x11), (0x2D, 0), (0x30, 0), (0x31, 0), (0x33, 0), (0x21, 0)):
        c("a9%02x 8d%02x21" % (value, port))
    at = 0xC000
    for (port, one), place in zip(data, (None, 0x5800, 0x4000)):
        if place is not None:
            c("a2%s 8e1621" % struct.pack("<H", place).hex())
        c("a9%02x 8d0043 a9%s 8d0143 a2%s 8e0243 a900 8d0443 a2%s 8e0543 a901 8d0b42" % (port == "18", port, struct.pack("<H", at).hex(), struct.pack("<H", len(one)).hex()))
        at += len(one)
    c("a20000 8e1621 a901 8d0043 a918 8d0143 a20080 8e0243 a901 8d0443 a2%s 8e0543 a901 8d0b42" % struct.pack("<H", len(back)).hex())
    c("a20000 8e0221 a08000")  # every other sprite is below the picture
    c.label("oam")
    c("a900 8d0421 a9f0 8d0421 a900 8d0421 8d0421 88")
    c.jump("d0", "oam")
    c("a978 8510 a970 8511 a90f 8d0021 a981 8d0042")
    c.label("for ever")
    c("cb")
    c.jump("80", "for ever")
    nmi = 0x8000 + len(c.bytes)
    c("e220 ad1042 a20000 8e0221 a510 8d0421 a511 8d0421 a900 8d0421 a930 8d0421 a20001 8e0221 a902 8d0421 a955 8d0421")
    c.label("busy")
    c("ad1242 2901")
    c.jump("d0", "busy")
    for bit, way in ((1, "e610"), (2, "c610"), (4, "e611"), (8, "c611")):
        c("ad1942 29%02x" % bit)
        c.jump("f0", bit)
        c(way)
        c.label(bit)
    c("40")
    rom = bytearray(0x10000)
    program = c.done()
    rom[:len(program)] = program
    whole = b"".join(one for _, one in data)
    rom[0x4000:0x4000 + len(whole)] = whole
    rom[0x8000:0x8000 + len(back)] = back
    rom[0x7FC0:0x7FE0] = b"SONIX TEST".ljust(21) + bytes((0x20, 0x00, 0x06, 0x00, 0x01, 0x00, 0x00)) + b"\xff\xff\0\0"
    for at in range(0x7FE0, 0x8000, 2):
        rom[at:at + 2] = struct.pack("<H", 0x8000)
    rom[0x7FEA:0x7FEC] = struct.pack("<H", nmi)
    total = sum(rom) & 0xFFFF
    rom[0x7FDC:0x7FE0] = struct.pack("<HH", total ^ 0xFFFF, total)
    return bytes(rom)


if __name__ == "__main__":
    with open(sys.argv[2], "wb") as file:
        file.write({"nes": nes, "md": md, "snes": snes}[sys.argv[1]]())
