#!/usr/bin/env python3
"""The tags of the plugin "tags" (plugins/tags): every format is made here, changed by the
plugin's own code and taken apart here again. The sound has to be the same bytes, reachable
from where the file says it is; what nobody asked to change has to be there; and a write
that is stopped at any of its steps has to leave the old file or the new one."""
import os, struct, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WORK = tempfile.mkdtemp(prefix="sonix-tags.")
PROBE = WORK + "/probe"
CODE = ["bytes", "text", "id3", "xiph", "mp4", "ape", "file", "length"]
WRAP = "-Wl," + ",".join("--wrap=" + n for n in ("pwrite", "rename", "ftruncate", "unlink"))
subprocess.run(["cc", "-std=gnu11", "-g", "-O1", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-D_FILE_OFFSET_BITS=64", "-I" + ROOT, "-o", PROBE, ROOT + "/tests/tags_probe.c", ROOT + "/plugins/sdk/common.c", WRAP] + [f"{ROOT}/plugins/tags/{n}.c" for n in CODE], check=True)

SOUND = bytes((i * 7 + (i >> 8) * 13) & 0x7F for i in range(70001))  # nothing in it looks like a head
JPEG = b"\xff\xd8\xff\xe0\0\x10JFIF\0\1\1\0\0\1\0\1\0\0\xff\xc0\0\x11\x08\0\x64\0\xc8\3\1\x22\0\2\x11\1\3\x11\1" + bytes(range(256)) * 60 + b"\xff\xd9"
OLD = b"\xff\xd8\xff\xe0OLDPICTURE" * 40


def run(*args, stop=None):
	env = dict(os.environ, SONIX_DATA=WORK)
	if stop:
		env["SONIX_STOP"] = str(stop)
	done = subprocess.run([PROBE, *args], capture_output=True, env=env)
	if done.returncode not in (0, 9):
		sys.exit(done.stderr.decode()[-3000:])
	return None if done.returncode == 9 else dict(line.split("=", 1) if "=" in line else (line, "") for line in done.stdout.decode().splitlines())


# --- the formats, made and taken apart -------------------------------------------------

def frame(name, data, version):
	size = struct.pack(">I", len(data)) if version < 4 else bytes((len(data) >> s) & 127 for s in (21, 14, 7, 0))
	return name + size + b"\0\0" + data if version > 2 else name + struct.pack(">I", len(data))[1:] + data


def id3(version, frames, space=0, flags=0):
	body = b"".join(frame(n, d, version) for n, d in frames) + bytes(space)
	if flags & 0x80:
		body = body.replace(b"\xff\0", b"\xff\0\0").replace(b"\xff\xfb", b"\xff\0\xfb").replace(b"\xff\xfe", b"\xff\0\xfe").replace(b"\xff\xd8", b"\xff\0\xd8").replace(b"\xff\xe0", b"\xff\0\xe0")
	return b"ID3" + bytes([version, 0, flags]) + bytes((len(body) >> s) & 127 for s in (21, 14, 7, 0)) + body


def id3_open(data):
	assert data[:3] == b"ID3" and data[3] in (3, 4) and not data[5]
	size = sum((data[6 + i] & 127) << (21 - 7 * i) for i in range(4))
	at, frames = 10, {}
	while at < 10 + size and data[at]:
		raw = data[at + 4:at + 8]
		length = struct.unpack(">I", raw)[0] if data[3] == 3 else sum(b << (21 - 7 * i) for i, b in enumerate(raw))
		frames.setdefault(data[at:at + 4], []).append(data[at + 10:at + 10 + length])
		at += 10 + length
	assert at <= 10 + size and not any(data[at:10 + size])
	return frames, 10 + size


def mp3_sound(data):
	frames, size = id3_open(data)
	kept(frames)
	return data[size:size + len(SOUND)], len(data) - size - len(SOUND) in (0, 128)


def kept(frames):
	if b"COMM" in frames:
		assert frames[b"COMM"] == [b"\0engkeep\0me"]


def picture_frame(kind, data):
	return b"\0image/jpeg\0" + bytes([kind]) + b"\0" + data


def comments(pairs):
	out = struct.pack("<I", 6) + b"vendor" + struct.pack("<I", len(pairs))
	return out + b"".join(struct.pack("<I", len(p)) + p for p in pairs)


def comments_open(data):
	size = struct.unpack("<I", data[:4])[0]
	assert data[4:4 + size] in (b"vendor", b"")
	at, out = 8 + size, []
	for _ in range(struct.unpack("<I", data[at - 4:at])[0]):
		size = struct.unpack("<I", data[at:at + 4])[0]
		out.append(data[at + 4:at + 4 + size])
		at += 4 + size
	return out, data[at:]


def flac(blocks):
	out = b"fLaC"
	for i, (kind, body) in enumerate(blocks):
		out += bytes([kind | (0x80 if i == len(blocks) - 1 else 0)]) + struct.pack(">I", len(body))[1:] + body
	return out + SOUND


INFO = bytes(range(34))
FLAC_PICTURE = struct.pack(">II", 3, 10) + b"image/jpeg" + struct.pack(">IIIIII", 0, 1, 1, 24, 0, len(OLD)) + OLD
FLAC_BACK = struct.pack(">II", 4, 10) + b"image/jpeg" + struct.pack(">IIIIII", 0, 1, 1, 24, 0, len(OLD)) + OLD


def flac_sound(data):
	at, last, kinds = data.index(b"fLaC") + 4, False, []
	while not last:
		last, kind, size = data[at] & 0x80, data[at] & 0x7F, struct.unpack(">I", b"\0" + data[at + 1:at + 4])[0]
		body = data[at + 4:at + 4 + size]
		kinds.append(kind)
		if kind == 0:
			assert body == INFO
		if kind == 4:
			pairs, _ = comments_open(body)
			assert body[:4] == bytes(4) or b"KEEP=me" in pairs
		if kind == 3:
			assert body == b"s" * 180
		at += 4 + size
	assert kinds[0] == 0 and kinds.count(4) <= 1
	return data[at:], True


def ogg_sum(page):
	crc = 0
	for byte in page:
		crc ^= byte << 24
		for _ in range(8):
			crc = (crc << 1 ^ 0x04C11DB7 if crc & 0x80000000 else crc << 1) & 0xFFFFFFFF
	return crc


def ogg_page(serial, number, flags, grain, lace, body):
	page = b"OggS\0" + bytes([flags]) + struct.pack("<QIII", grain, serial, number, 0) + bytes([len(lace)]) + bytes(lace) + body
	return page[:22] + struct.pack("<I", ogg_sum(page)) + page[26:]


def ogg(first, packets):
	pages = [ogg_page(77, 0, 2, 0, [len(first)], first)]
	lace, body = [], b"".join(packets)
	for packet in packets:
		lace += [255] * (len(packet) // 255) + [len(packet) % 255]
	at, goes_on = 0, 0
	while lace:
		now, lace = lace[:255], lace[255:]
		pages.append(ogg_page(77, len(pages), goes_on, 0, now, body[at:at + sum(now)]))
		at, goes_on = at + sum(now), int(now[-1] == 255)
	for at in range(0, 6000, 1000):
		pages.append(ogg_page(77, len(pages), 4 if at == 5000 else 0, at + 1000, [250] * 4, SOUND[at:at + 1000]))
	pages.append(ogg_page(78, 0, 2, 0, [5], b"other"))  # another stream behind it stays as it is
	return b"".join(pages)


SETUP = b"\5vorbis" + bytes(range(1, 200)) * 9


def ogg_sound(data):
	at, number, packets, open_ = 0, 0, [], b""
	while at < len(data):
		assert data[at:at + 4] == b"OggS"
		segments = data[at + 26]
		lace = data[at + 27:at + 27 + segments]
		size = 27 + segments + sum(lace)
		page = data[at:at + size]
		assert ogg_sum(page[:22] + bytes(4) + page[26:]) == struct.unpack("<I", page[22:26])[0], number
		if struct.unpack("<I", page[14:18])[0] == 77:
			assert struct.unpack("<I", page[18:22])[0] == number
			number += 1
			from_ = 27 + segments
			assert bool(page[5] & 1) == bool(open_)
			for one in lace:
				open_ += page[from_:from_ + one]
				from_ += one
				if one < 255:
					packets.append(open_)
					open_ = b""
		else:
			assert page.endswith(b"other")
		at += size
	opus = packets[0].startswith(b"OpusHead")
	pairs, rest = comments_open(packets[1][8 if opus else 7:])
	assert b"KEEP=me" in pairs and not any(rest[0 if opus else 1:]) and (opus or rest[0] == 1)
	assert opus or packets[2] == SETUP
	return b"".join(packets[2 if opus else 3:]), True


def atom(name, *bodies):
	body = b"".join(bodies)
	return struct.pack(">I", len(body) + 8) + name + body


def item(name, kind, value):
	return atom(name, atom(b"data", struct.pack(">II", kind, 0), value))


def mp4(items, first, wide=False, space=0, quick=False):
	head = atom(b"ftyp", b"M4A \0\0\0\0")

	def moov(where):
		places = [where + i * 7000 for i in range(10)]
		table = atom(b"co64", struct.pack(">II10Q", 0, 10, *places)) if wide else atom(b"stco", struct.pack(">II10I", 0, 10, *places))
		udta = b"" if items is None else atom(b"udta", atom(b"meta", b"" if quick else bytes(4), atom(b"hdlr", bytes(8), b"mdirappl", bytes(9)), atom(b"ilst", *items), atom(b"free", bytes(50))), b"" if not quick else bytes(4))
		return atom(b"moov", atom(b"mvhd", b"h" * 100), atom(b"trak", atom(b"mdia", atom(b"minf", atom(b"stbl", table)))), udta)

	if first:
		gap = atom(b"free", bytes(space)) if space else b""
		size = len(head) + len(moov(0)) + len(gap) + 8
		return head + moov(size) + gap + atom(b"mdat", SOUND)
	return head + atom(b"mdat", SOUND) + moov(len(head) + 8)


def atoms(data):
	at, out = 0, []
	while at + 8 <= len(data):
		size = struct.unpack(">I", data[at:at + 4])[0]
		if size < 8:
			break
		out.append((data[at + 4:at + 8], data[at + 8:at + size]))
		at += size
	assert at == len(data) or not any(data[at:]), at
	return out


def mp4_sound(data):
	top = dict(atoms(data))
	moov = dict(atoms(top[b"moov"]))
	assert moov[b"mvhd"] == b"h" * 100
	table = dict(atoms(dict(atoms(dict(atoms(dict(atoms(moov[b"trak"]))[b"mdia"]))[b"minf"]))[b"stbl"]))
	places = struct.unpack(">10I", table[b"stco"][8:]) if b"stco" in table else struct.unpack(">10Q", table[b"co64"][8:])
	return b"".join(data[p:p + 7000] for p in places) + SOUND[70000:], True


def ape_tag(items, head=True):
	body = b"".join(struct.pack("<II", len(v), f) + k + b"\0" + v for k, v, f in items)
	mark = b"APETAGEX" + struct.pack("<III", 2000, len(body) + 32, len(items))
	return (mark + struct.pack("<I", 0xA0000000) + bytes(8) if head else b"") + body + mark + struct.pack("<I", 0x80000000 if head else 0) + bytes(8)


def ape_sound(data):
	assert data[len(SOUND) + 4:len(SOUND) + 12] == b"APETAGEX"
	tail = data[len(SOUND) + 4:]
	if tail[-128:-125] == b"TAG":
		tail = tail[:-128]
	size, count = struct.unpack("<II", tail[-20:-12])
	assert tail[-32:-24] == b"APETAGEX" and size + 32 == len(tail)
	at, keys = 32, []
	for _ in range(count):
		length = struct.unpack("<I", tail[at:at + 4])[0]
		key = tail[at + 8:tail.index(b"\0", at + 8)]
		keys.append(key)
		at += 9 + len(key) + length
	assert at == len(tail) - 32 and len(set(keys)) == len(keys)
	return data[4:4 + len(SOUND)], True


def chunk(name, body, big):
	return name + struct.pack(">I" if big else "<I", len(body)) + body + bytes(len(body) & 1)


def riff(chunks, big):
	body = (b"AIFF" if big else b"WAVE") + b"".join(chunk(n, b, big) for n, b in chunks)
	return (b"FORM" if big else b"RIFF") + struct.pack(">I" if big else "<I", len(body)) + body


def riff_sound(data):
	big = data[:4] == b"FORM"
	assert struct.unpack(">I" if big else "<I", data[4:8])[0] == len(data) - 8
	at, sound = 12, None
	while at < len(data):
		size = struct.unpack(">I" if big else "<I", data[at + 4:at + 8])[0]
		body = data[at + 8:at + 8 + size]
		if data[at:at + 4] in (b"data", b"SSND"):
			sound = body
		elif data[at:at + 4] in (b"id3 ", b"ID3 "):
			kept(id3_open(body)[0])
		at += 8 + size + (size & 1)
	assert at == len(data)
	return sound, True


def dsf(tag):
	size = 28 + len(SOUND)
	return b"DSD " + struct.pack("<QQQ", 28, size + len(tag), size if tag else 0) + SOUND + tag


def dsf_sound(data):
	_, whole, at = struct.unpack("<QQQ", data[4:28])
	assert whole == len(data) and at == 28 + len(SOUND)
	id3_open(data[at:])
	return data[28:at], True


def utf16(text):
	return b"\1\xff\xfe" + text.encode("utf-16-le")


COMM = (b"COMM", b"\0engkeep\0me")
SHORT = b"TAG" + "Старое".encode("cp1251").ljust(30, b"\0") + b"x".ljust(30, b" ") + bytes(62) + b"\0\7\x11"
OPUS = b"OpusHead\1\2" + bytes(9)
VORBIS = b"\1vorbis" + bytes(23)
OLD_TEXT = {"title": "Старое", "artist": "Кто-то", "album": "Album", "year": "1999", "genre": "Rock", "track": "3/12"}
PAIRS = ["TITLE=Старое".encode(), "artist=Кто-то".encode(), b"KEEP=me", b"Album=Album", b"DATE=1999", b"GENRE=Rock", b"TRACKNUMBER=3/12"]
ITEMS = [item(b"\xa9nam", 1, "Старое".encode()), item(b"\xa9ART", 1, "Кто-то".encode()), item(b"\xa9alb", 1, b"Album"), item(b"\xa9day", 1, b"1999"), item(b"gnre", 0, struct.pack(">H", 18)), item(b"trkn", 0, struct.pack(">HHHH", 0, 3, 12, 0)), atom(b"----", b"keep")]
APE = [(b"Title", "Старое".encode(), 0), (b"ARTIST", "Кто-то".encode(), 0), (b"Album", b"Album", 0), (b"Year", b"1999", 0), (b"Genre", b"Rock", 0), (b"Track", b"3/12", 0), (b"Keep", b"me", 0)]


def id3_frames(version):
	names = {2: (b"TT2", b"TP1", b"TAL", b"TYE", b"TCO", b"TRK"), 3: (b"TIT2", b"TPE1", b"TALB", b"TYER", b"TCON", b"TRCK"), 4: (b"TIT2", b"TPE1", b"TALB", b"TDRC", b"TCON", b"TRCK")}[version]
	title = b"\0" + "Старое".encode("cp1251") if version < 4 else b"\3" + "Старое".encode()
	artist = utf16("Кто-то")
	comm = (b"COM", COMM[1]) if version == 2 else COMM
	return list(zip(names, (title, artist, b"\0Album\0", b"\x001999", b"\0(17)", b"\x003/12"))) + [comm]


FILES = {
	"22.mp3": (id3(2, id3_frames(2) + [(b"PIC", b"\0JPG\3\0" + OLD)]) + SOUND, mp3_sound, OLD_TEXT, 1),
	"23.mp3": (id3(3, id3_frames(3), 300) + SOUND + SHORT, mp3_sound, OLD_TEXT, 0),
	"apart.mp3": (id3(3, id3_frames(3) + [(b"APIC", picture_frame(3, OLD)), (b"APIC", picture_frame(4, OLD))], 30, 0x80) + SOUND, mp3_sound, OLD_TEXT, 1),
	"24.mp3": (id3(4, id3_frames(4)) + SOUND, mp3_sound, OLD_TEXT, 0),
	"short.mp3": (SOUND + SHORT, mp3_sound, {"title": "Старое", "artist": "x", "genre": "Rock", "track": "7"}, 0),
	"none.mp3": (SOUND, mp3_sound, {}, 0),
	"room.flac": (flac([(0, INFO), (3, b"s" * 180), (4, comments(PAIRS)), (1, bytes(30000))]), flac_sound, OLD_TEXT, 0),
	"tight.flac": (flac([(0, INFO), (4, comments(PAIRS)), (6, FLAC_PICTURE), (6, FLAC_BACK)]), flac_sound, OLD_TEXT, 1),
	"bare.flac": (flac([(0, INFO)]), flac_sound, {}, 0),
	"tagged.flac": (id3(3, [COMM]) + flac([(0, INFO), (4, comments(PAIRS))]), flac_sound, OLD_TEXT, 0),
	"v.ogg": (ogg(VORBIS, [b"\3vorbis" + comments(PAIRS) + b"\1", SETUP]), ogg_sound, OLD_TEXT, 0),
	"o.opus": (ogg(OPUS, [b"OpusTags" + comments(PAIRS)]), ogg_sound, OLD_TEXT, 0),
	"first.m4a": (mp4(ITEMS, True), mp4_sound, OLD_TEXT, 0),
	"room.m4a": (mp4(ITEMS, True, space=40000), mp4_sound, OLD_TEXT, 0),
	"wide.m4a": (mp4(ITEMS, True, wide=True), mp4_sound, OLD_TEXT, 0),
	"last.m4a": (mp4(ITEMS, False), mp4_sound, OLD_TEXT, 0),
	"quick.m4a": (mp4(ITEMS, True, quick=True), mp4_sound, OLD_TEXT, 0),
	"bare.m4a": (mp4(None, True), mp4_sound, {}, 0),
	"a.ape": (b"MAC " + SOUND + ape_tag(APE), ape_sound, OLD_TEXT, 0),
	"headless.wv": (b"wvpk" + SOUND + ape_tag(APE + [(b"Cover Art (Front)", b"c.jpg\0" + OLD, 2)], False) + SHORT, ape_sound, OLD_TEXT, 1),
	"bare.wv": (b"wvpk" + SOUND, ape_sound, {}, 0),
	"info.wav": (riff([(b"fmt ", b"f" * 16), (b"LIST", b"INFO" + chunk(b"INAM", "Старое".encode("cp1251"), False) + chunk(b"ICRD", b"1999", False)), (b"data", SOUND)], False), riff_sound, {"title": "Старое", "year": "1999"}, 0),
	"id3.wav": (riff([(b"fmt ", b"f" * 16), (b"id3 ", id3(3, id3_frames(3))), (b"data", SOUND)], False), riff_sound, OLD_TEXT, 0),
	"a.aiff": (riff([(b"COMM", b"c" * 18), (b"SSND", SOUND), (b"ID3 ", id3(4, id3_frames(4)))], True), riff_sound, OLD_TEXT, 0),
	"a.dsf": (dsf(id3(3, id3_frames(3))), dsf_sound, OLD_TEXT, 0),
	"bare.dsf": (dsf(b""), dsf_sound, {}, 0),
}
FIELDS = ("title", "artist", "album", "albumartist", "year", "genre", "track", "disc")
LONG = "Очень длинное название, которое не влезает на старое место — 試験 " * 3
picture = WORK + "/new.jpg"
open(picture, "wb").write(JPEG)


def look(path, sound, want, pictures, when):
	data = open(path, "rb").read()
	heard, well = sound(data)
	whole = SOUND[:6000] if path.endswith(("ogg", "opus")) else SOUND
	assert heard == whole and well, when
	have = run("get", path)
	for field in FIELDS:
		assert have[field] == want.get(field, ""), (when, field, have[field], want.get(field))
	assert have["picture"] == str(int(pictures)), when
	return data


def write(name, args, stop=None):
	return run("set", name, *args, stop=stop)


steps = 0
for name, (made, sound, said, pictured) in FILES.items():
	path = f"{WORK}/{name}"
	open(path, "wb").write(made)
	os.utime(path, (1_700_000_000, 1_700_000_000))
	have = run("get", path)
	assert {k: have[k] for k in FIELDS} == {k: said.get(k, "") for k in FIELDS}, (name, have)
	assert have["picture"] == str(pictured), name
	changes = [
		({"title": "Новое"}, False),
		({"artist": "Another", "albumartist": "Разные", "track": "5", "disc": "1/2", "genre": "Русский рок"}, False),
		({"title": LONG.strip(), "year": "2024"}, False),
		({}, True),
		({"title": "Ещё раз", "genre": "", "year": ""}, False),
	]
	want, seconds = dict(said), 1_700_000_000
	for number, (change, cover) in enumerate(changes):
		args = [f"{k}={v}" for k, v in change.items()] + (["picture=" + picture] if cover else [])
		when = f"{name}, change {number}"
		before = open(path, "rb").read()
		want = {**want, **change}
		pictured = pictured or cover
		result = write(path, args)
		assert result["result"] == "0", (when, result)
		after = look(path, sound, want, pictured, when)
		assert JPEG in after or not cover or name.endswith(("ogg", "opus")), when
		seconds += 2
		assert int(os.stat(path).st_mtime) == seconds, when
		assert not os.path.exists(WORK + "/undo") and not os.path.exists(WORK + "/.sonix-tags.new"), when
		# The power goes at every step of the same change.
		for stop in range(1, 200):
			open(path, "wb").write(before)
			ended = write(path, args, stop)
			run("get", path)
			left = open(path, "rb").read()
			assert left in (before, after), (when, stop)
			assert not os.path.exists(WORK + "/undo") and not os.path.exists(WORK + "/.sonix-tags.new"), (when, stop)
			steps += 1
			if ended is not None:
				assert left == after
				break
		os.utime(path, (seconds, seconds))
	assert run("set", path, "picture=")["result"] == "0"
	assert run("get", path)["picture"] == str(int(name in ("apart.mp3", "tight.flac"))), name  # the back cover stays

# What is cut or senseless is refused and left alone.
for name, (made, *_ ) in FILES.items():
	for part in (0, 3, 11, 40, 200, 900):
		path = f"{WORK}/cut-{name}"
		open(path, "wb").write(made[:part])
		run("get", path)
		if run("set", path, "title=x")["result"] != "0":
			assert open(path, "rb").read() == made[:part], (name, part)

# Russian once read as Latin comes back, and whatever is right stays as it is.
for text in ("Паруса", "Тихая река", "Ёлка — 2", "Кино"):
	for code in ("cp1251", "utf-8"):
		for taken in ("latin-1", "cp1252"):
			try:
				wrong = text.encode(code).decode(taken)
			except UnicodeDecodeError:
				continue  # a byte that one has no letter for
			assert run("repair", wrong)["right"] == text, (text, code, taken)
for text in ("", "Lanterns", "Паруса", "Björk", "Sigur Rós", "Mötley Crüe", "Où êtes-vous", "Café del Mar", "Ágætis byrjun", "夜に駆ける", "Beyoncé", "Señorita"):
	assert run("repair", text)["right"] == "", text

# The text beside a file is believed more than what is in it, by the player as well.
path = WORK + "/24.mp3"
open(path + ".tags", "w").write("title=Service\nREPLAYGAIN_TRACK_GAIN=-3.5\nalbum=Theirs\n")
assert run("get", path)["title"] == "Service"
assert run("set", path, "title=Mine")["result"] == "0"
assert run("get", path)["title"] == "Mine" and run("get", path)["album"] == "Theirs"
assert "REPLAYGAIN_TRACK_GAIN=-3.5" in open(path + ".tags").read()
open(path, "wb").write(open(path, "rb").read())

# Whether the words of the song are inside, as the player looks for them, and how long it is.
USLT = b"\0engwords of it"
LINES = b"[00:01.00]Words of it"
STREAM = bytes(10) + (44100 << 44 | 1 << 41 | 15 << 36 | 44100 * 200).to_bytes(8, "big") + bytes(16)
MVHD = bytes(12) + struct.pack(">II", 1000, 200400) + bytes(80)
MAC = b"MAC " + struct.pack("<HHIIIII", 3990, 0, 52, 24, 0, 0, 0) + bytes(24) + struct.pack("<HHIIIHHI", 2000, 0, 73728 * 4, 267552, 30, 16, 2, 44100) + bytes(100)
WV = b"wvpk" + struct.pack("<IHBBIII", 100, 0x407, 0, 0, 44100 * 200, 0, 22050) + struct.pack("<II", 9 << 23, 0) + bytes(100)
DSF = b"DSD " + struct.pack("<QQQ", 28, 400, 0) + b"fmt " + struct.pack("<QIIIIIIQII", 52, 1, 0, 2, 2, 2822400, 1, 2822400 * 200, 4096, 0) + bytes(300)
MP3 = b"\xff\xfb\x90\x00" + bytes(413)  # 128 kbit/s, 44100
XING = b"\xff\xfb\x90\x00" + bytes(32) + b"Xing" + struct.pack(">II", 1, 7656) + bytes(369)
SAID = {
	"lyrics.mp3": (id3(3, [(b"USLT", USLT)]) + XING + MP3 * 9, 1, 200),
	"bare-words.mp3": (id3(4, [(b"USLT", b"\0eng\0")]) + MP3 * 7656, 0, 200),
	"long-words.mp3": (id3(3, [(b"USLT", b"\0eng\0" + b"la " * 20000)]) + XING, 1, 200),
	"big-picture.mp3": (id3(3, [(b"APIC", picture_frame(3, OLD * 200))]) + XING, 0, 200),
	"times.mp3": (id3(4, [(b"SYLT", b"\0eng\2\1\0la\0\0\0\0\1")]) + b"junk" * 3000 + XING + MP3 * 9, 1, 200),
	"old.mp3": (id3(2, [(b"ULT", USLT)]) + XING + MP3, 1, 200),
	"uneven.mp3": (MP3 + b"\xff\xfb\xa0\x00" + bytes(518) + MP3 * 9, 0, 0),
	"words.flac": (flac([(0, STREAM), (4, comments([b"LYRICS=" + LINES]))]), 1, 200),
	"unsynced.flac": (flac([(0, STREAM), (4, comments([b"unsyncedlyrics=" + LINES]))]), 1, 200),
	"none.flac": (flac([(0, STREAM), (4, comments([b"LYRICS=", b"LYRICIST=Somebody"]))]), 0, 200),
	"words.m4a": (atom(b"ftyp", b"M4A \0\0\0\0") + atom(b"moov", atom(b"mvhd", MVHD), atom(b"udta", atom(b"meta", bytes(4), atom(b"ilst", item(b"\xa9lyr", 1, LINES))))), 1, 200),
	"words.ape": (MAC + ape_tag([(b"Lyrics", LINES, 0)]), 1, 200),
	"words.wv": (WV + ape_tag([(b"Title", b"x", 0)]), 0, 200),
	"words.dsf": (DSF, 0, 200),
	"words.wav": (riff([(b"fmt ", struct.pack("<HHIIHH", 1, 1, 100, 200, 2, 16)), (b"data", bytes(40000))], False), 0, 200),
	"words.aiff": (riff([(b"COMM", struct.pack(">HIH", 1, 20000, 16) + b"\x40\x05\xc8" + bytes(7)), (b"SSND", bytes(40000)), (b"ID3 ", id3(3, [(b"USLT", USLT)]))], True), 1, 200),
}
for name, (made, words, seconds) in SAID.items():
	open(WORK + "/" + name, "wb").write(made)
	have = run("get", WORK + "/" + name)
	assert (have["words"], have["seconds"]) == (str(words), str(seconds)), (name, have)
	assert have["picture"] == str(int(name == "big-picture.mp3")), name
	for part in (0, 5, 20, 60, 150, len(made) // 2):  # cut short: no matter what it says, it is said
		open(WORK + "/cut", "wb").write(made[:part])
		run("get", WORK + "/cut")

print(f"tags: {len(FILES)} files, 5 changes each, stopped at {steps} places: well")
