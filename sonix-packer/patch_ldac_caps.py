#!/usr/bin/env python3
"""Готовит копию BlueALSA, в которой приёмник LDAC объявляет одну ставку.

Наша 4.3. (и любой BlueZ) отвечает Reject на входящий AVDTP RECONFIGURE, а
телефон при LDAC перестраивает поток всякий раз, когда ставка согласованного
потока не равна ставке дорожки.  Если приёмник объявляет только 44,1 кГц,
перестраивать нечего.  Меняем ровно один байт в таблице возможностей именно
sink-эндпоинта; копия передатчика остаётся как была.
"""
import hashlib, shutil, sys

SRC = "/mnt/c/uncens/tmp-ls/bluealsa.bin"
DST = "/mnt/c/uncens/tmp-ls/bluealsa-r1"
OFF_SINK = 0x30702       # sampling_freq у "A2DP Sink (LDAC)"
OFF_SRC = 0x30786        # sampling_freq у "A2DP Source (LDAC)"
FREQ_44100 = 0x20
ALL_BUT_441 = 0x1c       # 48|88.2|96 - что должно исчезнуть

d = bytearray(open(SRC, "rb").read())

if len(d) <= OFF_SRC:
    sys.exit("размер файла %d не ожидается" % len(d))

for off, name in ((OFF_SINK, "priyemnik"), (OFF_SRC, "peredatchik")):
    print("%-12s 0x%05x bylo: %s" % (name, off, d[off:off+2].hex()))

if d[OFF_SINK] != 0x3c or d[OFF_SRC] != 0x3c:
    sys.exit("obazannykh baytov ne naideno: sink=%02x source=%02x" % (d[OFF_SINK], d[OFF_SRC]))

d[OFF_SINK] = FREQ_44100

if d[OFF_SINK] & ALL_BUT_441:
    sys.exit("stavki vse eshcho ostalis: %02x" % d[OFF_SINK])

open(DST, "wb").write(bytes(d))
digest = hashlib.sha256(open(DST, "rb").read()).hexdigest()
print("priyemnik  0x%05x stalo: %s (tolko 44,1 kGts)" % (OFF_SINK, d[OFF_SINK:OFF_SINK+2].hex()))
print("peredatchik ne tronut: %02x" % d[OFF_SRC])
print("razlichiy s isodnim: %d bayt" % sum(1 for a, b in zip(open(SRC, 'rb').read(), d) if a != b))
open(DST + ".sha256", "w").write("%s  %s\n" % (digest, DST))
shutil.copy(DST, "/root/sonix/rekkod/sonix-player-rekkod-mod-1.4.2/sonix-packer/bluealsa-r1")
open("/root/sonix/rekkod/sonix-player-rekkod-mod-1.4.2/sonix-packer/bluealsa-r1.sha256", "w").write(
    "%s  bluealsa-r1\n" % digest)
print("sha256: %s" % digest)
print("v pakovshchike: sonix-packer/bluealsa-r1 (+ .sha256)")
