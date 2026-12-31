#!/usr/bin/env python3
"""names.py OUT IN.dat... : the names of cartridges by the CRC-32 of what is in them.

IN are the lists of libretro-dats, in the format of clrmamepro. OUT, all numbers of 32
bits from the low end: "SGN1", how many, that many pairs (CRC-32, where the name begins)
by growing CRC-32, and the names, each ended with a zero.
"""
import re
import struct
import sys

names = {}
for path in sys.argv[2:]:
    game = ""
    with open(path, encoding="utf-8", errors="replace") as file:
        for line in file:
            said = re.match(r'\s+name "(.*)"', line)
            if said:
                game = said.group(1)
            crc = re.search(r" crc ([0-9A-Fa-f]{8})", line)
            if crc and game:
                names.setdefault(int(crc.group(1), 16), game)
at = 8 + 8 * len(names)
table, texts, where = b"", b"", {}
for crc in sorted(names):
    text = names[crc].encode() + b"\0"
    if text not in where:
        where[text] = at + len(texts)
        texts += text
    table += struct.pack("<II", crc, where[text])
with open(sys.argv[1], "wb") as file:
    file.write(b"SGN1" + struct.pack("<I", len(names)) + table + texts)
print("%s: %d names, %d bytes" % (sys.argv[1], len(names), at + len(texts)))
