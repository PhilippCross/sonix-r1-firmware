#!/usr/bin/env python3
"""The catalogues of music the plugin "tags" asks, for the tests. Local only.

    covers_mock.py PORT

With SONIX_HTTP_INSTEAD="PORT api.deezer.com itunes.apple.com cdn.covers.test" a player
built for the computer asks here for /host/path. What is asked is printed, a line each.
"""
import io
import json
import sys
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from PIL import Image, ImageDraw

PORT = int(sys.argv[1])
# artist, album, year, genre, tracks, the sky above and below and the light of its cover
ALBUM = [
    ("Северный мост", "Ночной экспресс", 1987, "Русский рок", ["Последний трамвай", "Ночной экспресс", "Станция Дальняя", "Проводница", "Огни большого депо"], "#0c1430", "#c05a50", "#ffe2a8"),
    ("Северный мост", "Ночной экспресс (Концерт в депо)", 1989, "Русский рок", ["Ночной экспресс", "Проводница"], "#241030", "#4a7a9a", "#f4f4f4"),
    ("Северный мост", "Ночной экспресс (Ремастер 2012)", 2012, "Русский рок", ["Последний трамвай", "Ночной экспресс"], "#102a2a", "#d8a860", "#fff4d8"),
    ("Северный мост", "Ночной экспресс и другие песни", 2001, "Русский рок", ["Ночной экспресс", "Мосты"], "#301818", "#e07a40", "#ffd070"),
    ("Тихая река", "Берег", 2004, "Инди", ["Берег", "Паруса"], "#3a6a8a", "#e8d8b8", "#ffffff"),
    ("Old Wave", "Lanterns", 1994, "Electronic", ["Lanterns", "Harbour"], "#181030", "#8a3a7a", "#ffc0e0"),
]


def picture(at, size):
    """A night, a light in the sky, hills, and rails that lead there."""
    top, low, light = (tuple(int(c[i:i + 2], 16) for i in (1, 3, 5)) for c in ALBUM[at][5:8])
    big = 800
    image = Image.new("RGB", (big, big))
    draw = ImageDraw.Draw(image)
    for y in range(big):
        k = min(1, y / 520)
        draw.line([0, y, big, y], fill=tuple(int(a + (b - a) * k) for a, b in zip(top, low)))
    x, y, r = 560 - at * 70, 190 + at * 20, 80
    draw.ellipse([x - r, y - r, x + r, y + r], fill=light)
    dark = tuple(c // 3 for c in top)
    middle = tuple((a + b) // 3 for a, b in zip(top, low))
    for shift, height, colour in ((at * 90, 420, middle), (300 + at * 50, 480, dark)):
        draw.polygon([(0, big)] + [(i * 100, height + 60 * ((i * 7 + shift // 50) % 3)) for i in range(9)] + [(big, big)], fill=colour)
    draw.rectangle([0, 600, big, big], fill=dark)
    for near, far in ((120, 385), (680, 415)):
        draw.line([(near, big), (far, 600)], fill=light, width=9)
    for i in range(7):
        k = (i / 7) ** 1.6
        edge = 600 + 200 * k
        draw.line([(385 - 300 * k, edge), (415 + 300 * k, edge)], fill=low, width=3 + int(10 * k))
    out = io.BytesIO()
    image.resize((size, size), Image.LANCZOS).save(out, "JPEG", quality=88)
    return out.getvalue()


def fits(words, at, title=""):
    artist, album = ALBUM[at][:2]
    text = f"{artist} {album} {title}".lower()
    return all(word in text for word in words.lower().split())


def deezer_cover(at):
    return f"https://cdn.covers.test/cover/{at}/250x250-000000-80-0-0.jpg"


def deezer_album(at):
    return {"id": 100 + at, "title": ALBUM[at][1], "cover_medium": deezer_cover(at)}


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def do_GET(self):
        print(urllib.parse.unquote_plus(self.path), flush=True)
        host, _, rest = self.path[1:].partition("/")
        path, _, query = rest.partition("?")
        ask = {k: v[0] for k, v in urllib.parse.parse_qs(query).items()}
        words = ask.get("q", ask.get("term", ""))
        if host == "cdn.covers.test":
            at, size = path.split("/")[1:3]
            return self.say(picture(int(at), int(size.split("x")[0])), "image/jpeg")
        songs = [(at, n, title) for at in range(len(ALBUM)) for n, title in enumerate(ALBUM[at][4])]
        if host == "api.deezer.com" and path == "search/album":
            data = [dict(deezer_album(at), artist={"name": ALBUM[at][0]}) for at in range(len(ALBUM)) if fits(words, at)]
        elif host == "api.deezer.com" and path == "search":
            data = [{"id": 1000 + at * 100 + n, "title": title, "artist": {"name": ALBUM[at][0]}, "album": deezer_album(at)} for at, n, title in songs if fits(words, at, title)]
        elif host == "api.deezer.com" and path.startswith("album/"):
            at = int(path.split("/")[1]) - 100
            artist, _, year, genre, tracks = ALBUM[at][:5]
            data = [{"title": title, "track_position": n + 1, "disk_number": 1, "artist": {"name": artist}} for n, title in enumerate(tracks)]
            if path.endswith("/tracks"):
                return self.say(json.dumps({"data": data}).encode())
            return self.say(json.dumps(dict(deezer_album(at), artist={"name": artist}, release_date=f"{year}-03-01", genres={"data": [{"name": genre}]}, tracks={"data": data})).encode())
        elif host == "api.deezer.com" and path.startswith("track/"):
            at, n = divmod(int(path.split("/")[1]) - 1000, 100)
            return self.say(json.dumps({"title": ALBUM[at][4][n], "track_position": n + 1, "disk_number": 1, "release_date": f"{ALBUM[at][2]}-03-01", "artist": {"name": ALBUM[at][0]}, "album": deezer_album(at)}).encode())
        elif host == "itunes.apple.com":
            return self.say(b'{"resultCount": 0, "results": []}')
        else:
            return self.send_error(404)
        self.say(json.dumps({"data": data, "total": len(data)}).encode())

    def say(self, body, kind="application/json"):
        self.send_response(200)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)


ThreadingHTTPServer(("127.0.0.1", PORT), Handler).serve_forever()
