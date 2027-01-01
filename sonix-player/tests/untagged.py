#!/usr/bin/env python3
"""Music that lacks something, for the plugin "tags": untagged.py CARD

  New music/Северный мост - Ночной экспресс/   an album with its tags and no cover
  New music/Old Wave/Lanterns (1994)/          another one
  New music/Разное/                            songs of different people: no tags at all, and
                                               one whose letters were taken for others
The catalogues that know them are tools/covers_mock.py.
"""
import pathlib
import subprocess
import sys
import tempfile
import wave

card = pathlib.Path(sys.argv[1])
album = card / "New music" / "Северный мост - Ночной экспресс"
mixed = card / "New music" / "Разное"
album.mkdir(parents=True)
mixed.mkdir()
with tempfile.TemporaryDirectory() as made:
    quiet = pathlib.Path(made) / "quiet.wav"
    with wave.open(str(quiet), "wb") as sound:
        sound.setnchannels(2)
        sound.setsampwidth(2)
        sound.setframerate(44100)
        sound.writeframes(bytes(44100 * 4 * 30))
    for number, title in enumerate(["Последний трамвай", "Ночной экспресс", "Станция Дальняя", "Проводница", "Огни большого депо"], 1):
        subprocess.run(["flac", "-s", "-f", f"--tag=TITLE={title}", "--tag=ARTIST=Северный мост", "--tag=ALBUM=Ночной экспресс",
                        f"--tag=TRACKNUMBER={number}", "-o", str(album / f"{number:02} {title}.flac"), str(quiet)], check=True)
    other = card / "New music" / "Old Wave" / "Lanterns (1994)"
    other.mkdir(parents=True)
    for number, title in enumerate(["Lanterns", "Harbour"], 1):
        subprocess.run(["lame", "--quiet", "-b", "128", "--tt", title, "--ta", "Old Wave", "--tl", "Lanterns", "--tn", str(number), str(quiet), str(other / f"{number:02}.mp3")], check=True)
    for name in ("Тихая река - Берег", "Another - Song"):
        subprocess.run(["lame", "--quiet", "-b", "128", str(quiet), str(mixed / f"{name}.mp3")], check=True)
    garbled = "Паруса".encode("cp1251").decode("latin-1"), "Тихая река".encode("cp1251").decode("latin-1")
    subprocess.run(["lame", "--quiet", "-b", "128", "--id3v2-utf16", "--tt", garbled[0], "--ta", garbled[1], str(quiet), str(mixed / "track7.mp3")], check=True)
