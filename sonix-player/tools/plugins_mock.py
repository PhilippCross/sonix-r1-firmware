#!/usr/bin/env python3
"""The project's release of plugins for the tests: made with tools/plugin_pack.py and
a key of its own, and served. Local only.

    plugins_mock.py PORT CONTROL_FILE FOLDER

FOLDER/key is written when all is ready: the public half in hex, for
SONIX_PLUGIN_KEY. What is wrong is a word in the control file, read again at each
request:
    ok       nothing
    newer    the catalog has 1.1.0 of the first plugin
    empty    a catalog of nothing
    forged   the catalog is signed with another key
    error    everything is refused, 503
    late     the catalog takes three seconds
    slow     a package takes some four seconds
    drop     the package's connection ends halfway, once in each download
    corrupt  one byte of the package is another
"""
import json
import shutil
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import plugin_pack  # noqa: E402

PROBE = r"""#!/bin/sh
# One of each thing a page can have.
say() { if [ "$SONIX_LANG" = ru ]; then printf '%s' "$2"; else printf '%s' "$1"; fi; }
esc() { printf '%s' "$1" | sed 's/\\/\\\\/g; s/"/\\"/g'; }
files() { # the music of a folder, for "play"
	comma=
	for file in "$SONIX_CARD/$1"/*.flac "$SONIX_CARD/$1"/*.mp3; do
		[ -f "$file" ] || continue
		printf '%s"%s/%s"' "$comma" "$(esc "$1")" "$(esc "${file##*/}")"
		comma=,
	done
}
case "$1" in
'')
	seen=$(cat "$SONIX_DATA/seen" 2>/dev/null || echo 0)
	seen=$((seen + 1))
	echo $seen > "$SONIX_DATA/seen"
	cat << EOF
{"text": "$(say "Opened: $seen. Version @VERSION@, firmware $SONIX_VERSION." "Открыт раз: $seen. Версия @VERSION@, прошивка $SONIX_VERSION.")",
 "field": {"hint": "$(say 'Say something' 'Скажите что-нибудь')", "open": "said"},
 "items": [
  {"title": "$(say 'On the card' 'На карте')", "heading": true},
  {"title": "$(say 'Folders' 'Папки')", "note": "$(say 'With music in them' 'С музыкой внутри')", "open": "folders"},
  {"title": "$(say 'Play Graphite' 'Слушать Graphite')", "play": [$(files Graphite)]},
  {"title": "$(say 'Play nothing' 'Слушать пустоту')", "play": "Nowhere/None.flac"},
  {"title": "$(say 'From the network' 'Из сети')", "heading": true},
  {"title": "$(say 'Ask a server' 'Спросить сервер')", "value": "JSON", "open": "net"},
  {"title": "$(say 'Ask a silent one' 'Спросить молчащий')", "open": "silent"},
  {"title": "$(say 'What goes wrong' 'Что идёт не так')", "heading": true},
  {"title": "$(say 'Never answer' 'Никогда не ответить')", "open": "slow"},
  {"title": "$(say 'Say nonsense' 'Сказать чепуху')", "open": "nonsense"},
  {"title": "$(say 'Fall' 'Упасть')", "open": "fall"},
  {"title": "$(say 'A line that leads nowhere' 'Строка, которая никуда не ведёт')"}],
 "note": "$(say 'A plugin of the tests.' 'Плагин для проверок.')"}
EOF
	;;
folders)
	printf '{"title": "%s", "items": [' "$(say Folders 'Папки')"
	comma=
	for folder in "$SONIX_CARD"/*/; do
		name=${folder%/}
		name=${name##*/}
		count=$(ls "$folder" | grep -c -E '\.(flac|mp3)$')
		[ "$count" -gt 0 ] || continue
		printf '%s{"title": "%s", "value": "%d", "open": "folder %s"}' "$comma" "$(esc "$name")" "$count" "$(esc "$name")"
		comma=,
	done
	printf ']}'
	;;
'folder '*)
	name=${1#folder }
	printf '{"title": "%s", "items": [{"title": "%s", "play": [%s]}]}' "$(esc "$name")" "$(say 'Play all' 'Слушать всё')" "$(files "$name")"
	;;
said) printf '{"title": "%s", "text": "«%s»", "toast": "%s"}' "$(say Heard 'Услышано')" "$(esc "$2")" "$(say 'Heard you' 'Услышала')" ;;
net) printf '{"fetch": "@BASE@/answer.json", "open": "net answer"}' ;;
'net answer') printf '{"title": "%s", "text": "%s: %s"}' "$(say Answer 'Ответ')" "$SONIX_STATUS" "$(esc "$(sed 's/.*"word": "\([^"]*\)".*/\1/')")" ;;
silent) printf '{"fetch": "http://127.0.0.1:1/", "open": "net answer"}' ;;
file) printf '{"fetch": "file:///etc/passwd", "open": "net answer"}' ;;
again) printf '{"fetch": "@BASE@/answer.json", "open": "again"}' ;;
env) env | sort | sed 's/"/\\"/g' | awk 'BEGIN { printf "{\"text\": \"" } { printf "%s;", $0 } END { printf "\"}" }' ;;
slow) sleep 30 ;;
nonsense) echo 'this is not a page' ;;
fall) echo '{}'; exit 3 ;;
esac
"""
ENGINE = "#!/bin/sh\nexec sleep 60\n"


def icon(path, lines):
    from PIL import Image, ImageDraw

    picture = Image.new("RGBA", (232, 232))
    draw = ImageDraw.Draw(picture)
    for line in lines:
        draw.line([(x * 8, y * 8) for x, y in line], fill="white", width=20, joint="curve")
        for x, y in line:
            draw.ellipse([x * 8 - 10, y * 8 - 10, x * 8 + 10, y * 8 + 10], fill="white")
    picture.save(path)


def plugin(folder, manifest, files, lines):
    shutil.rmtree(folder, ignore_errors=True)
    (folder / "files").mkdir(parents=True)
    (folder / "plugin.json").write_text(json.dumps(manifest, ensure_ascii=False), encoding="utf-8")
    for name, text in files.items():
        (folder / "files" / name).write_text(text, encoding="utf-8")
    icon(folder / "icon.png", lines)
    return str(folder)


def make(folder, base):
    key, other, source = folder / "test.pem", folder / "other.pem", folder / "source"
    plugin_pack.keygen(str(key))
    plugin_pack.keygen(str(other))
    card = [[(5, 8), (5, 22), (24, 22), (24, 10), (15, 10), (12, 7), (6, 7), (5, 8)], [(10, 16), (19, 16)]]
    waves = [[(6, 11), (15, 9), (23, 12)], [(7, 16), (15, 14), (22, 17)], [(8, 21), (15, 19), (20, 21)]]

    def probe(version):
        text = PROBE.replace("@VERSION@", version).replace("@BASE@", base)
        return plugin(source / ("probe-" + version), {
            "id": "probe", "version": version, "kind": "pages", "entry": "run.sh", "author": "Sonix", "needs": "1.0",
            "name": {"en": "Card tour", "ru": "Обзор карты"},
            "about": {"en": "Folders with music and their files", "ru": "Папки с музыкой и файлы в них"},
            "text": {"en": "Shows the folders of the card that have music in them, and plays them.", "ru": "Показывает папки карты, в которых есть музыка, и включает их. Каждая страница собирается заново, поэтому всегда говорит о том, что лежит на карте сейчас."},
        }, {"run.sh": text, "notes-" + version + ".txt": "of this version only\n"}, card)

    engine = plugin(source / "spotify", {
        "id": "spotify", "version": "0.8.0", "kind": "service", "entry": "sonix_spotify", "author": "Sonix",
        "name": "Spotify", "about": {"en": "The engine of the Spotify page", "ru": "Движок для страницы Spotify"},
    }, {"sonix_spotify": ENGINE}, waves)
    future = plugin(source / "future", {
        "id": "future", "version": "2.0", "kind": "pages", "entry": "run.sh", "needs": "99.0",
        "name": {"en": "From the future", "ru": "Из будущего"},
    }, {"run.sh": "#!/bin/sh\necho '{}'\n"}, card)
    plugin_pack.main(["pack", str(key), str(folder / "ok"), probe("1.0.0"), engine, future])
    shutil.copytree(folder / "ok", folder / "newer")
    plugin_pack.main(["pack", str(key), str(folder / "newer"), probe("1.1.0")])
    (folder / "empty").mkdir()
    plugin_pack.main(["catalog", str(key), str(folder / "empty")])
    plugin_pack.main(["pack", str(other), str(folder / "forged"), str(source / "probe-1.1.0")])
    (folder / "key.new").write_text(plugin_pack.public_key(str(key)).hex())
    (folder / "key.new").rename(folder / "key")


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def do_GET(self):
        mode = CONTROL.read_text().strip()
        print(mode, self.path, self.headers.get("Range", ""), flush=True)
        name = self.path.lstrip("/")
        path = FOLDER / (mode if (FOLDER / mode).is_dir() else "ok") / name
        try:
            if mode == "error":
                self.send_error(503)
            elif name == "answer.json":
                self.send('{"word": "привет"}'.encode(), "ok")
            elif "/" in name or not path.is_file():
                self.send_error(404)
            else:
                if mode == "late":
                    time.sleep(3)
                self.send(path.read_bytes(), mode if name.endswith(".zip") else "ok")
        except (BrokenPipeError, ConnectionResetError):
            pass  # stopped by the listener

    def send(self, data, mode):
        first = 0
        asked = self.headers.get("Range", "")
        if asked.startswith("bytes="):
            first = int(asked[6:].split("-")[0])
        self.send_response(206 if first else 200)
        if first:
            self.send_header("Content-Range", f"bytes {first}-{len(data) - 1}/{len(data)}")
        self.send_header("Content-Length", str(len(data) - first))
        self.end_headers()
        if mode == "corrupt":
            data = data[:-40] + bytes([data[-40] ^ 1]) + data[-39:]
        if mode == "drop" and not first:
            self.wfile.write(data[:len(data) // 2])
            self.close_connection = True
            return
        step = max(1, (len(data) - first) // 16)
        for at in range(first, len(data), step):
            self.wfile.write(data[at:at + step])
            self.wfile.flush()
            if mode == "slow":
                time.sleep(0.25)


if __name__ == "__main__":
    PORT, CONTROL, FOLDER = int(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    make(FOLDER, f"http://127.0.0.1:{PORT}")
    ThreadingHTTPServer(("127.0.0.1", PORT), Handler).serve_forever()
