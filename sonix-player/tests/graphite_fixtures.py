#!/usr/bin/env python3
"""Generate disposable audio and artwork for the native UI runner."""
from pathlib import Path
import subprocess
import sys
import wave
import shutil
import zipfile
import os
from PIL import Image, ImageDraw

root = Path(sys.argv[1])
card = root / "card" / "Graphite"
card.mkdir(parents=True, exist_ok=True)
image = Image.new("RGB", (320, 320), (33, 37, 46))
draw = ImageDraw.Draw(image)
draw.rectangle((32, 32, 144, 288), fill=(183, 117, 78))
draw.rectangle((160, 32, 288, 288), fill=(67, 101, 122))
image.save(root / "cover.jpg")
wave_path = root / "silence.wav"
with wave.open(str(wave_path), "wb") as audio:
    audio.setnchannels(2)
    audio.setsampwidth(2)
    audio.setframerate(44100)
    audio.writeframes(bytes(44100 * 4 * 60))
if os.environ.get("SONIX_UI_TEST_PAUSE_WAIT"):
    shutil.copy2(wave_path, card / "Pause-WAV.wav")
for filename, title, album, year in [
    ("Time", "Time", "The Dark Side of the Moon", "1973"),
    ("Echoes", "Echoes - Live at Wembley, 1974", "Meddle", "1971"),
]:
    output = card / (filename + ".flac")
    subprocess.run([
        "flac", "--silent", "--force", f"--tag=TITLE={title}",
        "--tag=ARTIST=Pink Floyd", f"--tag=ALBUM={album}",
        f"--tag=DATE={year}", "--tag=GENRE=Rock", f"--output-name={output}", str(wave_path),
    ], check=True)

if any(os.environ.get("SONIX_UI_TEST_" + name) for name in ("COVER_SWIPE", "THROWS", "SHUFFLE")):
    # Three records, each with its own picture inside the file: a swipe between
    # them changes the artwork, which is the case the row's park has to carry.
    swipe = root / "card" / "Swipe"
    swipe.mkdir(parents=True, exist_ok=True)
    for name, colour in [("A", (200, 60, 60)), ("B", (60, 160, 70)), ("C", (60, 90, 200))]:
        art = Image.new("RGB", (600, 600), colour)
        ImageDraw.Draw(art).rectangle((150, 150, 450, 450), fill=(240, 240, 240))
        picture = root / f"swipe-{name}.jpg"
        art.save(picture, quality=90)
        subprocess.run(["flac", "--silent", "--force", f"--tag=TITLE=Swipe {name}",
                        "--tag=ARTIST=Swipe test", f"--tag=ALBUM=Swipe album {name}",
                        f"--picture={picture}", f"--output-name={swipe / (name + '.flac')}",
                        str(wave_path)], check=True)

if os.environ.get("SONIX_UI_TEST_ZVUK_WAVE"):
    # What tools/zvuk_mock.py serves as every track's "high": the wave plays.
    subprocess.run(["lame", "--quiet", "-b", "128", str(wave_path), str(root / "high.mp3")], check=True)

if os.environ.get("SONIX_UI_TEST_YANDEX_COVERS"):
    # What tools/yandex_mock.py serves: one MP3 for every track, and a cover of
    # its own colour for each of the six (graphite_stream_covers.inc knows them).
    subprocess.run(["lame", "--quiet", "-b", "128", str(wave_path), str(root / "t103.mp3")], check=True)
    for number, colour in enumerate([(220, 30, 30), (30, 190, 40), (30, 60, 230), (230, 220, 30), (220, 40, 220), (30, 220, 220)]):
        Image.new("RGB", (400, 400), colour).save(root / f"cover-{5000 + number}.jpg", quality=95)

if os.environ.get("SONIX_UI_TEST_SAVE_LIST") or os.environ.get("SONIX_UI_TEST_SAVE_LAYOUT"):
    # A FLAC as Yandex gives it (encrypted), and one for every "flac" of Zvuk's.
    subprocess.run(["flac", "--silent", "--force", f"--output-name={root / 'native.flac'}", str(wave_path)], check=True)
    for name in ("moovfirst.mp4", "moovlast.mp4"):
        shutil.copy2(root / "native.flac", root / name)
    subprocess.run(["openssl", "enc", "-aes-128-ctr", "-K", "00112233445566778899aabbccddeeff", "-iv", "0" * 32,
                    "-in", str(root / "native.flac"), "-out", str(root / "t102.enc")], check=True)

audio_books = root / "card" / "Audiobooks" / ("\u041a\u043d\u0438\u0433\u0438 - " + "Long library folder " * 6)
if os.environ.get("SONIX_UI_TEST_UX_CONTEXT"):
    subprocess.run(["flac", "--silent", "--force", "--tag=TITLE=Dogs",
                    "--tag=ARTIST=Pink Floyd", "--tag=ALBUM=Animals",
                    f"--output-name={root / 'Dogs.flac'}", str(wave_path)], check=True)
audio_books.mkdir(parents=True, exist_ok=True)
book_wave = root / "book.wav"
with wave.open(str(book_wave), "wb") as audio:
    audio.setnchannels(2)
    audio.setsampwidth(2)
    audio.setframerate(44100)
    audio.writeframes(bytes(44100 * 4 * 120))
subprocess.run(["flac", "--silent", "--force", "--tag=TITLE=Home resume", "--tag=ALBUM=Home resume",
                f"--output-name={audio_books / 'Home resume.flac'}", str(book_wave)], check=True)

if os.environ.get("SONIX_UI_TEST_FEEDBACK"):
    single = root / "card" / "Audiobooks" / "Feedback single.flac"
    tags = ["--tag=TITLE=Feedback single", "--tag=ALBUM=Feedback single"]
    for i in range(3):
        tags += [f"--tag=CHAPTER{i+1:03}=00:{i*40//60:02}:{i*40%60:02}.000",
                 f"--tag=CHAPTER{i+1:03}NAME=Chapter {i+1}"]
    subprocess.run(["flac", "--silent", "--force", *tags, f"--output-name={single}", str(book_wave)], check=True)
    parts = single.parent / "Feedback parts"
    parts.mkdir()
    for i in range(2):
        subprocess.run(["flac", "--silent", "--force", "--tag=ALBUM=Feedback parts",
                        f"--tag=TITLE=Part {i+1}", f"--output-name={parts / (str(i+1)+'.flac')}", str(book_wave)], check=True)

if os.environ.get("SONIX_UI_TEST_BOOK_PLACES"):
    # A book of three files, and two recordings of twenty-five minutes that lie
    # among the music, where no audiobook scan reads them.
    parts = root / "card" / "Audiobooks" / "Parts"
    parts.mkdir()
    for i in range(3):
        subprocess.run(["flac", "--silent", "--force", "--tag=ALBUM=Parts",
                        f"--tag=TITLE=Part {i+1}", f"--output-name={parts / (str(i+1)+'.flac')}", str(book_wave)], check=True)
    stories = root / "card" / "Stories"
    stories.mkdir()
    for name in ("One", "Two"):
        subprocess.run(["flac", "--silent", "--force", "--force-raw-format", "--endian=little", "--sign=signed",
                        "--channels=1", "--bps=16", "--sample-rate=22050", f"--tag=TITLE=Story {name}",
                        "--tag=ARTIST=Reader", "--tag=ALBUM=Stories", f"--output-name={stories / (name + '.flac')}", "-"],
                       input=bytes(22050 * 2 * 60 * 25), check=True)

if os.environ.get("SONIX_UI_TEST_SPEED"):
    # A card like a real one: 40 albums of 15 tracks, a picture of its own in each.
    short = root / "short.wav"
    with wave.open(str(short), "wb") as audio:
        audio.setnchannels(2)
        audio.setsampwidth(2)
        audio.setframerate(44100)
        audio.writeframes(bytes(44100 * 4 * 200))
    for number in range(40):
        album = root / "card" / "Speed" / f"Album {number:02}"
        album.mkdir(parents=True)
        art = Image.new("RGB", (600, 600), (40 + number * 5, 200 - number * 4, (number * 37) % 256))
        ImageDraw.Draw(art).ellipse((90, 90, 510, 510), fill=((number * 53) % 256, 90, 200 - number * 3))
        art.save(root / "speed.jpg", quality=90)
        for track in range(1, 16):
            to = album / f"{track:02}.flac"
            if track == 1:
                subprocess.run(["flac", "--silent", "--force", f"--picture={root / 'speed.jpg'}", f"--output-name={to}", str(short)], check=True)
            else:
                shutil.copy2(album / "01.flac", to)
        for track in range(1, 16):
            subprocess.run(["metaflac", f"--set-tag=TITLE={'ABCDEFGHIJKLMNOPQRSTUVWXYZ'[(number * 15 + track) % 26]} track {track} of the album {number}",
                            f"--set-tag=ARTIST=Artist number {number // 2}", f"--set-tag=ALBUM=Album {number:02}", f"--set-tag=TRACKNUMBER={track}",
                            f"--set-tag=DATE={1970 + number}", str(album / f"{track:02}.flac")], check=True)

books = root / "card" / "Ebook"
books.mkdir(parents=True, exist_ok=True)
with zipfile.ZipFile(books / "Graphite.epub", "w") as book:
    book.writestr("mimetype", "application/epub+zip")
    book.writestr("META-INF/container.xml", '<?xml version="1.0"?><container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="book.opf" media-type="application/oebps-package+xml"/></rootfiles></container>')
    book.writestr("book.opf", '<?xml version="1.0"?><package xmlns="http://www.idpf.org/2007/opf" version="2.0" unique-identifier="id"><metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>Graphite reading check</dc:title><dc:creator>UI audit</dc:creator><dc:identifier id="id">graphite-test</dc:identifier><dc:language>en</dc:language></metadata><manifest><item id="chapter" href="chapter.xhtml" media-type="application/xhtml+xml"/></manifest><spine><itemref idref="chapter"/></spine></package>')
    book.writestr("chapter.xhtml", '<html xmlns="http://www.w3.org/1999/xhtml"><head><title>Reading check</title></head><body><h1>One quiet evening</h1>' + '<p>The music stopped, and the room became quiet. This short fixture checks reading controls, line wrapping and page navigation.</p>' * 20 + '</body></html>')
subprocess.run(["metaflac", f"--import-picture-from={root / 'cover.jpg'}", str(card / "Echoes.flac")], check=True)
for number in range(1, 13):
    track = card / f"Audit-{number:02}.flac"
    shutil.copy2(card / "Echoes.flac", track)
    subprocess.run([
        "metaflac", "--remove-tag=TITLE", "--remove-tag=ARTIST", "--remove-tag=ALBUM",
        f"--set-tag=TITLE=Artwork check {number:02}", "--set-tag=ARTIST=UI audit",
        "--set-tag=ALBUM=Artwork audit", f"--set-tag=TRACKNUMBER={number}", str(track)
    ], check=True)
