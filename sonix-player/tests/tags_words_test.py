#!/usr/bin/env python3
"""The search for lyrics of the plugin "tags" (plugins/tags/words.c, wordpages.c): its program
is run as the player runs it, with answers of a catalogue made here. Which words are taken by
themselves, what is passed over, and that nothing makes it stand still. After `make plugins`."""
import json, os, struct, subprocess, sys, tempfile, time, urllib.parse

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PAGE = ROOT + "/build_plugins/host/tags/files/tags_page"
CARD = tempfile.mkdtemp(prefix="sonix-words.")
DATA = CARD + "/.data"
os.mkdir(DATA)


def track(path, seconds, **tags):
	"""The head of a FLAC, which is all the plugin reads."""
	pairs = [f"{k}={v}".encode() for k, v in tags.items()]
	comments = struct.pack("<I", 1) + b"v" + struct.pack("<I", len(pairs)) + b"".join(struct.pack("<I", len(p)) + p for p in pairs)
	info = bytes(10) + (44100 << 44 | 1 << 41 | 15 << 36 | 44100 * seconds).to_bytes(8, "big") + bytes(16)
	os.makedirs(os.path.dirname(f"{CARD}/{path}"), exist_ok=True)
	with open(f"{CARD}/{path}", "wb") as f:
		f.write(b"fLaC\0" + len(info).to_bytes(3, "big") + info + b"\x84" + len(comments).to_bytes(3, "big") + comments + bytes(200))


def record(title, artist, seconds, text, timed=True, album="Album", voiceless=False):
	return {"trackName": title, "artistName": artist, "albumName": album, "duration": float(seconds), "instrumental": voiceless,
			"plainLyrics": text, "syncedLyrics": "\n".join(f"[00:{i + 1:02}.00] {l}" for i, l in enumerate(text.split("\n"))) if text and timed else None}


CATALOGUE = [
	record("Right", "One", 200, "right words\nof it"),
	record("Right", "One", 300, "of a concert"),
	record("Longer", "One", 260, "other length\nsame words"),
	record("Together", "One feat. Two", 180, "of the two"),
	record("Half", "One", 150, "with times"),
	record("Half", "One", 151, "without times", timed=False),
	record("Quiet", "One", 100, None, voiceless=True),
	record("Alike", "Another", 120, "not theirs"),
	record("Песня", "Группа", 120, "слова"),
]


class Gone(Exception):
	pass


asked = []
instead = {}  # a title: what comes in place of the answer, (status, body) or None for nothing at all


def answer(url):
	assert url.startswith("https://lrclib.net/api/") and len(url) < 1024, url
	path, _, query = url.partition("?")
	ask = {k: v[0] for k, v in urllib.parse.parse_qs(query).items()}
	title, artist = ask.get("track_name", ask.get("q", "")), ask.get("artist_name", "")
	asked.append(title)
	if title in instead:
		if instead[title] is None:
			raise Gone
		return instead[title]
	if path.endswith("/get"):
		for one in CATALOGUE:
			if (one["trackName"].lower(), one["artistName"].lower()) == (title.lower(), artist.lower()) and abs(one["duration"] - float(ask.get("duration", one["duration"]))) <= 2:
				return 200, json.dumps(one).encode()
		return 404, b""
	words = f"{title} {artist}".lower().split()
	return 200, json.dumps([o for o in CATALOGUE if all(w in f"{o['trackName']} {o['artistName']}".lower() for w in words)]).encode()


def page(open_, text="", now=""):
	env = dict(SONIX_CARD=CARD, SONIX_DATA=DATA, SONIX_OWN=CARD, SONIX_LANG="en", SONIX_VERSION="1.6.2", SONIX_STATUS="0", SONIX_NOW=now)
	body = b""
	for fetches in range(7):
		done = subprocess.run([PAGE, open_, text], input=body, capture_output=True, env=env)
		assert done.returncode == 0 and not done.stderr, (open_, done)
		made = json.loads(done.stdout)
		assert len(done.stdout) < 256 * 1024
		if "fetch" not in made:
			return made
		assert fetches < 6, "more questions than a page may have"
		status, body = answer(made["fetch"])
		env["SONIX_STATUS"], open_ = str(status), made["open"]


def titles(made):
	return [i["title"] for i in made["items"] if not i.get("heading") and not i.get("button")]


def button(made, begins):
	return next((i["open"] for i in made["items"] if i.get("button") and i["title"].startswith(begins)), None)


def search(scope, begin="Find all"):
	made = page("lb:" + scope)
	made = page(button(made, begin))
	while "refresh" in made:
		made = page("lb:" + scope)
	return made


def words(path):
	try:
		return open(f"{CARD}/{path}.lrc", encoding="utf-8").read()
	except FileNotFoundError:
		return None


track("A/right.flac", 200, TITLE="Right", ARTIST="One")
track("A/longer.flac", 200, TITLE="Longer", ARTIST="One")
track("A/together.flac", 181, TITLE="Together (feat. Two)", ARTIST="One; Two")
track("A/half.flac", 151, TITLE="Half", ARTIST="One")
track("A/quiet.flac", 100, TITLE="Quiet", ARTIST="One")
track("A/alike.flac", 120, TITLE="Alike", ARTIST="One")
track("B/Группа - Песня.flac", 121)
track("B/garbled.flac", 120, TITLE="Песня".encode("cp1251").decode("latin-1"), ARTIST="Группа".encode("cp1251").decode("latin-1"))
# What is not to be asked for by itself.
track("B/inside.flac", 200, TITLE="Right", ARTIST="One", LYRICS="its own")
track("B/beside.flac", 200, TITLE="Right", ARTIST="One")
open(CARD + "/B/beside.LRC", "w").write("its own")
track("B/by its name.flac", 200, TITLE="Right", ARTIST="One")
open(CARD + "/B/Right.txt", "w").write("its own")
track("C/long.flac", 1300, TITLE="Right", ARTIST="One")
track("C/book.flac", 200, TITLE="Right", ARTIST="One", GENRE="Audiobook")
track("C/without.flac", 200, TITLE="Right (Instrumental)", ARTIST="One")
track("C/nobody.flac", 200, TITLE="Right", ARTIST="Unknown Artist")
track("Podcast/one.flac", 200, TITLE="Right", ARTIST="One")

made = page("lb:")
assert [(i["title"], i["value"]) for i in made["items"] if "value" in i] == [("A", "6"), ("B", "2")], made
made = search("")
assert made["toast"] == "Lyrics found: 6", made
assert words("A/right") == "[00:01.00] right words\n[00:02.00] of it\n"
assert words("A/longer") == "other length\nsame words\n"  # its times are of another recording
assert "of the two" in words("A/together") and "[" in words("A/together")
assert words("A/half") == "[00:01.00] with times\n"  # the exact one has none, and another as long has
assert words("B/Группа - Песня") == words("B/garbled") == "[00:01.00] слова\n"
assert words("A/quiet") is None and words("A/alike") is None and not [f for f in os.listdir(CARD + "/C") if f.endswith("lrc")]
assert open(CARD + "/B/beside.LRC").read() == "its own"
assert titles(made) == ["A", "Look through the card again"] and made["items"][1]["value"] == "1"  # "Alike": the other one has nothing to sing
asked.clear()
made = search("A", "Look for those")
assert set(asked) == {"Alike"} and titles(made) == ["A", "Alike"] and button(made, "Find all") is None, (asked, made)

# One track: all there is, what fits first; words of another length are offered as words only.
made = page("l:A/longer.flac")
assert made["items"][1]["title"] == "There are some already" and made["items"][-1]["open"] == "lp:0"
made = page("lp:0")
assert [i["title"] for i in made["items"] if i.get("button")] == ["Save the words only", "Save with the times"] and made["note"] == "other length\nsame words"
made = page("lk:0:t", now="A/longer.flac")
assert made["changed"] == ["A/longer.flac"] and made["back"] == 2 and words("A/longer").startswith("[00:01.00]")
made = page("lo:A/longer.flac")
assert made["note"] == "other length\nsame words" and button(made, "Delete") == "ly:A/longer.flac"
assert button(page("ly:A/longer.flac"), "Yes") == "lz:A/longer.flac" and words("A/longer")
assert page("lz:A/longer.flac")["toast"] == "Deleted" and words("A/longer") is None
assert "Nothing found" in titles(page("l:A/alike.flac")) and "There are no words in it" in titles(page("l:A/quiet.flac"))
assert "Right" in titles(page("lw", "right one"))
assert page("lyrics", "A/right.flac")["items"] and page("lk:0:t")["leave"]

# An answer that cannot be read, a service that has no time, and no answer at all.
for name in ("D/a.flac", "D/b.flac"):
	track(name, 200, TITLE="Broken " + name[2], ARTIST="One")
instead["Broken a"] = (200, b'[{"trackName":"Broken a","plainLyr')
assert titles(search("D"))[1:] == ["Broken a", "Broken b"]
instead["Broken a"] = (503, b"")
made = page(button(page("lb:D"), "Look for those"))
assert "later" in made["toast"] and button(made, "Find all")
instead["Broken a"] = None
asked.clear()
for attempt in range(4):
	old = DATA + "/words.part.auto"
	if os.path.exists(old):
		os.utime(old, (time.time() - 60,) * 2)
	try:
		made = search("D")
		break
	except Gone:
		pass
assert attempt == 2 and asked.count("Broken a") == 2 and "Broken b" in asked and button(made, "Find all"), (attempt, asked)

print("words: well")
