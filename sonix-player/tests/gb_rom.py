#!/usr/bin/env python3
"""A cartridge of the tests' own: gb_rom.py OUT.gb [color]

A landscape and a ball that goes where the cross says; A is a beep; the battery's memory
counts how many times it was switched on. Nothing in it is anybody else's.
"""
import math
import sys

from PIL import Image, ImageDraw

BAYER = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]


def scene():
    """160x144 points of 0 (light) to 3 (dark)."""
    shade = Image.new("L", (160, 144), 0)
    draw = ImageDraw.Draw(shade)
    for y in range(144):
        draw.line((0, y, 160, y), fill=int(150 - y * 1.1) if y < 100 else 0)
    draw.ellipse((112, 14, 144, 46), fill=0)
    for x in range(160):
        far = int(84 + 10 * math.sin(x / 17) + 6 * math.sin(x / 7 + 1))
        near = int(106 + 8 * math.sin(x / 23 + 2))
        draw.line((x, far, x, 144), fill=130)
        draw.line((x, near, x, 144), fill=205)
    for x in range(6, 160, 22):
        draw.polygon([(x, 126), (x + 6, 108), (x + 12, 126)], fill=255)
        draw.line((x + 6, 126, x + 6, 130), fill=255)
    for i, letter in enumerate("SONIX"):
        draw.text((12 + i * 14, 14), letter, fill=255)
    points = shade.load()
    out = [[0] * 160 for _ in range(144)]
    for y in range(144):
        for x in range(160):
            level = points[x, y] / 255 * 3
            out[y][x] = min(3, int(level + (BAYER[y % 4][x % 4] + 0.5) / 16))
    return out


def tile(points, x0, y0):
    out = bytearray()
    for y in range(8):
        low = high = 0
        for x in range(8):
            p = points[y0 + y][x0 + x]
            low |= (p & 1) << (7 - x)
            high |= (p >> 1) << (7 - x)
        out += bytes((low, high))
    return bytes(out)


def graphics():
    ball = [[0] * 16 for _ in range(16)]
    for y in range(16):
        for x in range(16):
            d = math.hypot(x - 7.5, y - 7.5)
            if d < 7.8:
                ball[y][x] = 3 if d > 6.6 else 2 if x + y > 18 else 1
    for x, y in ((5, 6), (5, 7), (10, 6), (10, 7), (5, 10), (6, 11), (7, 11), (8, 11), (9, 11), (10, 10)):
        ball[y][x] = 3
    tiles = [tile(ball, 0, 0), tile(ball, 0, 8), tile(ball, 8, 0), tile(ball, 8, 8)]
    points, known, rows = scene(), {}, []
    for ty in range(18):
        for tx in range(32):
            one = tile(points, tx * 8, ty * 8) if tx < 20 else tiles[0]
            if one not in known:
                # A tile set holds 256: past that the nearest one stands in.
                if len(tiles) < 256:
                    known[one] = len(tiles)
                    tiles.append(one)
                else:
                    known[one] = min(range(4, 256), key=lambda i: sum(bin(a ^ b).count("1") for a, b in zip(tiles[i], one)))
            rows.append(known[one])
    return b"".join(tiles), bytes(rows)


class Code:
    def __init__(self, at):
        self.at, self.bytes, self.labels, self.jumps = at, bytearray(), {}, []

    def __call__(self, *what):
        self.bytes += bytes(what)

    def word(self, op, value):
        self(op, value & 255, value >> 8)

    def label(self, name):
        self.labels[name] = len(self.bytes)

    def jump(self, op, name):
        self(op, 0)
        self.jumps.append((len(self.bytes), name))

    def done(self):
        for at, name in self.jumps:
            way = self.labels[name] - at
            assert -128 <= way < 128, name
            self.bytes[at - 1] = way & 255
        return bytes(self.bytes)


def rom(color):
    tiles, table = graphics()
    TILES, TABLE = 0x1000, 0x2800
    c = Code(0x150)

    def out(port, value):
        c(0x3E, value, 0xE0, port)

    def copy(to, source, size, name):
        c.word(0x21, to), c.word(0x11, source), c.word(0x01, size)
        c.label(name)
        c(0x1A, 0x22, 0x13, 0x0B, 0x78, 0xB1)
        c.jump(0x20, name)

    c(0xF3)
    c.word(0x31, 0xFFFE)
    c.label("off")
    c(0xF0, 0x44, 0xFE, 144)
    c.jump(0x20, "off")
    out(0x40, 0)
    copy(0x8000, TILES, len(tiles), "tiles")
    copy(0x9800, TABLE, len(table), "table")
    c.word(0x21, 0xFE00), c(0xAF, 0x06, 160)
    c.label("oam")
    c(0x22, 0x05)
    c.jump(0x20, "oam")
    out(0x47, 0xE4), out(0x48, 0xE4)
    if color:
        for port, shades in ((0x68, (0x7FDA, 0x7E8D, 0x1E68, 0x0504)), (0x6A, (0x7FFF, 0x03FF, 0x021F, 0x0842))):
            out(port, 0x80)
            for value in shades:
                out(port + 1, value & 255), out(port + 1, value >> 8)
    c.word(0x21, 0x0000), c(0x36, 0x0A)  # the battery's memory is open
    c.word(0xFA, 0xA000), c(0x3C), c.word(0xEA, 0xA000)
    c(0x3E, 80), c.word(0xEA, 0xC000), c(0x3E, 104), c.word(0xEA, 0xC001)
    out(0x26, 0x80), out(0x25, 0xFF), out(0x24, 0x77)
    out(0x40, 0x97)

    c.label("frame")
    c.label("wait")
    c(0xF0, 0x44, 0xFE, 144)
    c.jump(0x20, "wait")
    c.word(0x21, 0xFE00)  # the ball: two sprites of 8 by 16
    for half in range(2):
        c.word(0xFA, 0xC001), c(0x22)
        c.word(0xFA, 0xC000)
        if half:
            c(0xC6, 8)
        c(0x22, 0x3E, 2 * half, 0x22, 0xAF, 0x22)
    out(0x00, 0x20)
    c(0xF0, 0x00, 0xF0, 0x00, 0x47)  # b: the cross, 0 is held
    for bit, place, step in ((0, 0xC000, 0x3C), (1, 0xC000, 0x3D), (2, 0xC001, 0x3D), (3, 0xC001, 0x3C)):
        c(0xCB, 0x40 | bit << 3)
        c.jump(0x20, "not%d" % bit)
        c.word(0xFA, place), c(step), c.word(0xEA, place)
        c.label("not%d" % bit)
    out(0x00, 0x10)
    c(0xF0, 0x00, 0xF0, 0x00, 0xCB, 0x47)
    c.jump(0x20, "quiet")
    for port, value in ((0x11, 0x80), (0x12, 0xF1), (0x13, 0x00), (0x14, 0x87)):
        out(port, value)
    c.label("quiet")
    c.label("over")
    c(0xF0, 0x44, 0xFE, 144)
    c.jump(0x28, "over")
    c(0xC3, 0, 0)
    end = len(c.bytes)
    program = bytearray(c.done())
    frame = 0x150 + c.labels["frame"]
    program[end - 2:end] = bytes((frame & 255, frame >> 8))

    data = bytearray(b"\xff" * 0x8000)
    data[0x100:0x104] = b"\x00\xc3\x50\x01"
    data[0x104:0x150] = bytes(0x4C)
    data[0x134:0x13B] = b"SONIX T"
    data[0x143] = 0x80 if color else 0
    data[0x147], data[0x148], data[0x149] = 0x03, 0, 2
    data[0x14D] = -sum(b + 1 for b in data[0x134:0x14D]) & 255
    data[0x150:0x150 + len(program)] = program
    assert 0x150 + len(program) < TILES
    data[TILES:TILES + len(tiles)] = tiles
    data[TABLE:TABLE + len(table)] = table
    whole = sum(data) - data[0x14E] - data[0x14F]
    data[0x14E], data[0x14F] = whole >> 8 & 255, whole & 255
    return bytes(data)


if __name__ == "__main__":
    with open(sys.argv[1], "wb") as file:
        file.write(rom(len(sys.argv) > 2))
