"""A card somebody has been listening to: listens.py CARD [days [seed]]

Puts Music/ there, short silent files with tags and a cover for every album, and in
.local/listens the log the player writes for the plugins (src/system/plugins/listenlog.h),
as many days back from now. The same seed gives the same habits.
"""
import datetime, pathlib, random, subprocess, sys, tempfile, zlib
from PIL import Image, ImageDraw

ALBUMS = [  # artist, album, year, genre, rate, bits, how much it is liked, tracks
    ("Pink Floyd", "The Dark Side of the Moon", 1973, "Progressive Rock", 192000, 24, 9, ["Time", "Money", "Us and Them", "Brain Damage", "Breathe", "Eclipse", "On the Run"]),
    ("Pink Floyd", "Wish You Were Here", 1975, "Progressive Rock", 96000, 24, 5, ["Welcome to the Machine", "Have a Cigar", "Wish You Were Here"]),
    ("Radiohead", "In Rainbows", 2007, "Alternative", 44100, 24, 7, ["15 Step", "Bodysnatchers", "Nude", "Reckoner", "House of Cards", "Videotape"]),
    ("Кино", "Группа крови", 1988, "Русский рок", 44100, 16, 8, ["Группа крови", "Закрой за мной дверь, я ухожу", "Война", "Спокойная ночь", "Легенда"]),
    ("Miles Davis", "Kind of Blue", 1959, "Jazz", 192000, 24, 5, ["So What", "Freddie Freeloader", "Blue in Green", "All Blues", "Flamenco Sketches"]),
    ("Daft Punk", "Random Access Memories", 2013, "Electronic", 88200, 24, 6, ["Giorgio by Moroder", "Instant Crush", "Get Lucky", "Contact"]),
    ("Massive Attack", "Mezzanine", 1998, "Trip Hop", 44100, 16, 5, ["Angel", "Teardrop", "Inertia Creeps", "Black Milk"]),
    ("Мумий Тролль", "Морская", 1997, "Русский рок", 44100, 16, 4, ["Вдруг ушли поезда", "Утекай", "Владивосток 2000", "Девочка"]),
    ("Nina Simone", "Wild Is the Wind", 1966, "Jazz", 96000, 24, 3, ["Four Women", "Lilac Wine", "Wild Is the Wind"]),
    ("Kraftwerk", "Trans-Europe Express", 1977, "Electronic", 44100, 16, 3, ["Europe Endless", "The Hall of Mirrors", "Trans-Europe Express"]),
    ("Queen", "A Night at the Opera", 1975, "Rock", 44100, 16, 4, ["Bohemian Rhapsody", "Love of My Life", "'39"]),
    ("Björk", "Homogenic", 1997, "Electronic", 44100, 16, 2, ["Jóga", "Bachelorette", "Hunter"]),
    ("Сплин", "Гранатовый альбом", 1998, "Русский рок", 44100, 16, 3, ["Орбит без сахара", "Выхода нет", "Мария и Хуана"]),
    ("Ludovico Einaudi", "Una Mattina", 2004, "Neoclassical", 44100, 16, 3, ["Una Mattina", "Nuvole bianche", "Ora"]),
]
STREAMS = [("The Weeknd", "After Hours", 2020, "Pop", ["Blinding Lights", "Save Your Tears", "In Your Eyes"]), ("Земфира", "Вендетта", 2005, "Русский рок", ["Прогулка", "Самолёт", "Небомореоблака"]), ("Hania Rani", "Esja", 2019, "Neoclassical", ["Eden", "Glass", "Sun"])]


def cover(path, seed):
    r = random.Random(seed)
    a, b = (tuple(r.randrange(20, 236) for _ in range(3)) for _ in range(2))
    image = Image.new("RGB", (400, 400), a)
    draw = ImageDraw.Draw(image)
    for i in range(6):
        k = i / 6
        draw.ellipse([40 * k * 5, 40 * k * 5, 400 - 20 * k * 5, 400 - 20 * k * 5], fill=tuple(int(x + (y - x) * k) for x, y in zip(a, b)))
    image.save(path, quality=88)


def main():
    card = pathlib.Path(sys.argv[1])
    days = int(sys.argv[2]) if len(sys.argv) > 2 else 800
    r = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 7)
    songs = []
    with tempfile.TemporaryDirectory() as made:
        made = pathlib.Path(made)
        (made / "quiet.raw").write_bytes(bytes(44100 * 2 * 2 * 60))
        subprocess.run(["flac", "-s", "-f", "--force-raw-format", "--endian=little", "--sign=signed", "--channels=2", "--bps=16", "--sample-rate=44100", "-o", str(made / "quiet.flac"), str(made / "quiet.raw")], check=True)
        for artist, album, year, genre, rate, bits, liked, titles in ALBUMS:
            folder = card / "Music" / artist / album
            folder.mkdir(parents=True, exist_ok=True)
            cover(made / "cover.jpg", artist + album)
            for number, title in enumerate(titles, 1):
                file = folder / f"{number:02} {title}.flac"
                file.write_bytes((made / "quiet.flac").read_bytes())
                subprocess.run(["metaflac", f"--set-tag=TITLE={title}", f"--set-tag=ARTIST={artist}", f"--set-tag=ALBUM={album}", f"--set-tag=DATE={year}", f"--set-tag=GENRE={genre}", f"--set-tag=TRACKNUMBER={number}", f"--import-picture-from={made / 'cover.jpg'}", str(file)], check=True)
                songs.append(("card", "FLAC", rate, bits, title, artist, album, genre, year, str(file.relative_to(card)), r.randrange(150, 480), liked))
    for artist, album, year, genre, titles in STREAMS:
        for title in titles:
            songs.append(("yandex", "MP3", 44100, 16, title, artist, album, genre, year, f".local/yandex/{zlib.crc32(title.encode()) % 10**7}.mp3", r.randrange(150, 260), 3))
    lines = {}

    def note(when, heard, length, mark, source, codec, rate, bits, title, artist, album, genre, year, file):
        month = datetime.datetime.fromtimestamp(when).strftime("%Y-%m")
        lines.setdefault(month, []).append("\t".join(map(str, [when, heard, length, mark, source, codec, rate, bits, title, artist, album, genre, year, file])) + "\n")

    now = datetime.datetime.now()
    # Somebody meets a few of them only on the way, and leaves one behind.
    since = {artist: (0 if i < 5 else r.randrange(0, max(1, int(days * 0.95)))) for i, artist in enumerate(sorted({s[5] for s in songs}, key=lambda a: a != "Pink Floyd"))}
    for back in range(days, -1, -1):
        day = now.replace(hour=0, minute=0, second=0, microsecond=0) - datetime.timedelta(days=back)
        if r.random() < 0.13 and back > 9:
            continue
        for at, chance, long in ((7.8, 0.45 if day.weekday() < 5 else 0.05, 40), (13, 0.25, 30), (21.3, 0.8, 85), (23.6, 0.3, 45)):
            if r.random() > chance or day.timestamp() + (at + 2.5) * 3600 > now.timestamp():
                continue
            when = int(day.timestamp() + (at + r.gauss(0, 0.5)) * 3600)
            end = when + r.randrange(long * 20, long * 90)
            kind = r.random()
            if kind < 0.05:
                note(when, 1500, 0, "", "radio", "MP3", 44100, 16, "Radio Paradise", "", "", "", 0, "")
                continue
            if kind < 0.12:
                note(when, 600, 32000, "c", "book", "MP3", 44100, 16, "Мастер и Маргарита", "Михаил Булгаков", "", "", 0, "Audiobooks/Мастер и Маргарита.m4b")
                note(when + 600, 1300, 32000, "", "book", "MP3", 44100, 16, "Мастер и Маргарита", "Михаил Булгаков", "", "", 0, "Audiobooks/Мастер и Маргарита.m4b")
                continue
            known = [s for s in songs if since[s[5]] <= days - back and not (s[5] == "Queen" and back < 90)]
            album = None
            while when < end and when < now.timestamp() - 400:
                if album and r.random() < 0.6:
                    song = album.pop(0)
                else:
                    song = r.choices(known, [s[11] for s in known])[0]
                    album = [s for s in known if s[6] == song[6] and s[9] > song[9]]
                album = album or None
                *about, length, _ = song
                heard = length if r.random() < 0.82 else r.randrange(5, length)
                note(when, heard, length, "", *about)
                when += heard + 2
    folder = card / ".local" / "listens"
    folder.mkdir(parents=True, exist_ok=True)
    for month, text in lines.items():
        (folder / f"{month}.tsv").write_text("".join(text), encoding="utf-8")
    (folder / "ready").touch()


main()
