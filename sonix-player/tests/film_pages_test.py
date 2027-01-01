#!/usr/bin/env python3
"""What the list of films says (plugins/video/page.c) about a card that is made for it: what
is to be gone on with, how far each series is, and where the lines lead. The films are not
looked into: what the plugin would have noted of them is written beside them beforehand."""
import json
import os
import shutil
import subprocess
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WORK = tempfile.mkdtemp(prefix="film-pages-")
CARD, PAGE = WORK + "/card", WORK + "/video_page"
DATA = CARD + "/.data"
OTHER = ["notes.c", "psp.c", "shelf.c", "page.c"]

# Of each: where it was left, when it was watched, whether to its end.
FILMS = {
    "Video/Наруто/01.mp4": (0, 100, 1), "Video/Наруто/02.mp4": (0, 110, 1), "Video/Наруто/03.mp4": (600, 120, 0), "Video/Наруто/04.mp4": (0, 0, 0),
    "Video/Мост/Сезон 1/01.mp4": (0, 200, 1), "Video/Мост/Сезон 1/02.mp4": (0, 210, 1), "Video/Мост/Сезон 2/01.mp4": (0, 0, 0), "Video/Мост/Сезон 2/02.mp4": (0, 0, 0),
    "Video/Мост 2/Мост 2 - 1.mp4": (0, 0, 0), "Video/Мост 2/Мост 2 - 2.mp4": (0, 0, 0),
    "Video/Блич - 01.mp4": (0, 90, 1), "Video/Блич - 02 Тест.mp4": (0, 0, 0), "Video/Блич - 03.mp4": (0, 0, 0),
    "Video/Фильм один.mp4": (300, 80, 0), "Video/Старое кино/Старое кино.mp4": (0, 70, 1),
    "MP_ROOT/Триган/Триган 1.mp4": (0, 10, 1), "MP_ROOT/Триган/Триган 2.mp4": (0, 11, 1),
    "Video/Обёртка/Внутри/1 серия.mp4": (0, 0, 0), "Video/Обёртка/Внутри/2 серия.mp4": (0, 0, 0),
}


def notes(films):
    with open(DATA + "/films", "w", encoding="utf-8") as file:
        for path, (at, when, seen) in films.items():
            file.write(f"1100\t1440\t480\t272\t{at}\t{when}\t{seen}\t1\th264\t\t{path}\n")


def page(open_="", language="ru"):
    env = dict(os.environ, SONIX_CARD=CARD, SONIX_DATA=DATA, SONIX_PLUGIN=WORK, SONIX_LANG=language)
    out = subprocess.run([PAGE, open_], env=env, capture_output=True, text=True, timeout=30)
    assert out.returncode == 0 and not out.stderr, out.stderr
    return json.loads(out.stdout.replace("\u00a0", " "))  # a number keeps its "мин" on its line


def lines(doc):
    """A heading as "# it", a line as what it says: title, note, how much of it, where to."""
    out = []
    for item in doc.get("items", []):
        if item.get("heading"):
            out.append("# " + item["title"])
        else:
            out.append((item["title"], item.get("note"), item.get("share"), item.get("open") or item.get("screen")))
    return out


def check(got, want):
    for i in range(max(len(got), len(want))):
        a, b = got[i] if i < len(got) else None, want[i] if i < len(want) else None
        assert a == b, f"line {i}: {a}, not {b}"


os.makedirs(DATA)
subprocess.run(["cc", "-std=gnu11", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-I.", *["plugins/video/" + name for name in OTHER], "plugins/sdk/common.c", "-o", PAGE], cwd=ROOT, check=True)
assert page()["text"].startswith("Видео пока нет")
for path in FILMS:
    os.makedirs(os.path.dirname(f"{CARD}/{path}"), exist_ok=True)
    with open(f"{CARD}/{path}", "w", encoding="ascii") as file:
        file.write("x" * 1100)
notes(FILMS)

first = page()
assert first["settings"] == "settings" and "title" not in first and "refresh" not in first
check(lines(first), [
    "# Продолжить просмотр",
    ("Мост", "Дальше: Сезон 2 · Серия 1 · 24 мин", None, "Video/Мост/Сезон 2/01.mp4"),
    ("Наруто", "Серия 3 · осталось 14 мин", 41, "Video/Наруто/03.mp4"),
    ("Блич", "Дальше: Серия 2 · Тест · 24 мин", None, "Video/Блич - 02 Тест.mp4"),
    "# Сериалы",
    ("Блич", "Просмотрено 1 из 3", 33, "by:блич"),
    ("Мост", "Просмотрено 2 из 4", 50, "dir:Мост"),
    ("Мост 2", "Серий: 2", None, "dir:Мост 2"),
    ("Наруто", "Просмотрено 2 из 4", 50, "dir:Наруто"),
    ("Обёртка", "Серий: 2", None, "dir:Обёртка"),
    ("Триган", "Просмотрено 2 из 2", 100, "dir:Триган"),
    "# Фильмы",
    ("Старое кино", "24 мин · Просмотрено", None, "Video/Старое кино/Старое кино.mp4"),
    ("Фильм один", "осталось 19 мин", 20, "Video/Фильм один.mp4"),
])
naruto = page("dir:Наруто")
assert naruto["title"] == "Наруто"
check(lines(naruto), [
    "# Продолжить просмотр",
    ("Серия 3", "осталось 14 мин", 41, "Video/Наруто/03.mp4"),
    "# Все серии",
    ("Серия 1", "24 мин · Просмотрено", None, "Video/Наруто/01.mp4"),
    ("Серия 2", "24 мин · Просмотрено", None, "Video/Наруто/02.mp4"),
    ("Серия 3", "осталось 14 мин", 41, "Video/Наруто/03.mp4"),
    ("Серия 4", "24 мин · 480 × 272", None, "Video/Наруто/04.mp4"),
])
check(lines(page("dir:Мост")), [ # the first season is seen: on with the second
    "# Продолжить просмотр",
    ("Сезон 2 · Серия 1", "24 мин · 480 × 272", None, "Video/Мост/Сезон 2/01.mp4"),
    "# Все серии",
    ("Сезон 1", "Просмотрено 2 из 2", 100, "dir:Мост/Сезон 1"),
    ("Сезон 2", "Серий: 2", None, "dir:Мост/Сезон 2"),
])
bleach = page("by:блич")
assert bleach["title"] == "Блич" and lines(bleach)[1][0] == "Серия 2 · Тест" and len(lines(bleach)) == 6
check(lines(page("dir:Триган")), [("Серия 1", "24 мин · Просмотрено", None, "MP_ROOT/Триган/Триган 1.mp4"), ("Серия 2", "24 мин · Просмотрено", None, "MP_ROOT/Триган/Триган 2.mp4")])
wrapped = page("dir:Обёртка") # a folder with nothing but a folder in it is not stopped at
assert wrapped["title"] == "Обёртка" and [line[0] for line in lines(wrapped)] == ["Серия 1", "Серия 2"]

switch = page("set:gather")["items"][-1]
assert switch["switch"] is False and switch["open"] == "set:gather" and switch["stay"] is True
loose = [line for line in lines(page()) if line[0].startswith("Блич")]
assert [line[0] for line in loose] == ["Блич - 01", "Блич - 02 Тест", "Блич - 03"]
assert page("set:gather")["items"][-1]["switch"] is True

# All of a series is seen: it is no longer gone on with. Begun again it is.
seen = dict(FILMS, **{"Video/Наруто/03.mp4": (0, 120, 1), "Video/Наруто/04.mp4": (0, 130, 1)})
notes(seen)
assert ("Наруто", "Просмотрено 4 из 4", 100, "dir:Наруто") in lines(page()) and lines(page("dir:Наруто"))[0][0] == "Серия 1"
notes(dict(seen, **{"Video/Наруто/01.mp4": (60, 300, 0)}))
assert lines(page())[1] == ("Наруто", "Серия 1 · осталось 23 мин", 4, "Video/Наруто/01.mp4")

for language in "en ru de es fr it nl pl pt cs zh ja".split():
    for open_ in "", "dir:Мост", "settings":
        assert "items" in page(open_, language)
shutil.rmtree(WORK)
print("film pages: PASS")
