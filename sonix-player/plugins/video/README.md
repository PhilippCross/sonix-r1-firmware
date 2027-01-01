# Films

Two programs. `video_page` is the list; `video_play` is the film's screen, and, as
`video_play -look <film> <picture.jpg>`, the one who tells the list what a film is.

| | |
| --- | --- |
| `page.c` | the list: what is to be gone on with, the series, the films |
| `shelf.c` | which files are films, which of them belong together, what comes after which |
| `notes.c` | what is remembered of every film: its size, length, how far it was watched |
| `psp.c` | a PSP's file is called M4V00001.MP4 and has its name inside |
| `play.c` | the screen: buttons, fingers, subtitles, when which picture is drawn |
| `film.c` | the engine: three threads and a clock |
| `paint.c` | a decoded picture to the panel: colours, size and turn in one go |
| `subs.c` | an .srt file beside the film |
| `ffmpeg.sh` | builds the part of ffmpeg that is needed for the player |
| `ffmpeg-r1.patch` | what is changed in it: H.264 for this processor |

Films are looked for in `Video`, `Videos`, `Movies`, `Films`, `Видео`, `Фильмы` and a PSP's
`MP_ROOT`, and in the root of the card itself. For each page of its own the list opens
the files it does not know yet, a few at a time, and keeps what it learned in
`.local/plugin-data/video/films`, with a small picture of each in `posters`.

## Series

- **A folder is a series**, and a folder in it is a season. A folder with one film in it is a
  film. The folders a PSP makes by itself, `100MNV01`, are none.
- **Films in no folder are gathered** when they are called the same and have different numbers:
  `Naruto - 01`, `[Group]_Naruto_[02]_[720p]`, `Show.S01E02.Title`, `Мост 3 серия`. A name may
  have several numbers. Which one is the part's is told by the others: with what stands before
  it there are the most of them. Years are none. The switch is in the settings.
- **A part is shown as "Серия 2 · Title"**, without the name that all have, the size and the
  codec, where most of a folder's files are of that name; otherwise as its file is named.
  `01-04` is "Серия 1–4". Of a folder's name the `[Group]`, `(PSP)` and `720p` are left out.
- **What to go on with** is the part left in the middle, or the one after the last that was
  seen: of the same folder, then of a folder called the same but for its number, "Season 2".
  A film left with less than six hundredths to go, and three minutes at most, has been seen.
- **At the end** the next one is offered and waits for a finger. It is played by the same
  program: the sound stays open at the rate it was opened for.

## Why it is made this way

There was a film player in the firmware once. What went wrong in it, and what is done
instead:

- **One thread read the file, decoded sound and picture, and slept until the next one was
  due.** A heavy picture kept the sound waiting, and it broke off. Now the reader, the sound
  and the picture have a thread each, and the sound is decoded more than half a second ahead.
- **Time was the time of day**, set right now and then by the sound: after a pause, and with
  a card that is not exactly at 44100, the two drifted apart. Now what is heard *is* the
  time (`sonix_sound_heard`), and the picture goes by it. Without sound the time of day does.
- **A picture that was late was still decoded, only not shown**, which saves the cheapest
  part. Now a second of pictures is kept ready, and step by step, while that runs out, what
  costs most is left out: see below.
- **Colours, size and turning were done on the interface's thread**, each into a buffer of
  its own, and then LVGL drew the whole screen again. Now it is one pass from the decoder's
  picture into the panel's, and only what changed is shown. PSP pictures (480 wide) have a
  way of their own for 5/3, which is what fills 800.
- **It took the sound away from the player by hand** and always turned it into 44100. The
  toolkit's sound goes through the player, at 44100 or 48000 as the film has it.
- **The buttons stayed upright when the film lay on its side**, nothing was remembered, and
  four megabytes of ffmpeg were in everybody's firmware. ffmpeg was built for size; here it
  is built for speed.

## When there is too much

A film for the PSP has some 500 kbit/s, but where all of the picture moves it has 3000 to
7000 for some seconds: of 111 films half had five seconds of 2000 and more. Those take the
processor longer than they last. So:

- **Up to 32 pictures are ready beforehand**, as memory allows: 6 MB of them, which is 26 of
  a PSP's and a second, and not fewer than four, however large they are.
- **What is given up goes by how much of that is left** (`hurry` in `film.c`), so that it is
  little and early, not much and late: no smoothing between blocks in the pictures no other
  is made from, then every other one of those left out, then all of them, then no smoothing
  at all, and far behind everything up to the next picture that stands by itself. More than
  half of a film's pictures are such that no other is made from them.
- **H.264 is decoded by code for this processor.** ffmpeg has only plain C for a MIPS32
  without vectors. `ffmpeg-r1.patch` works on two points in one register where it moves,
  mixes and adds blocks, and keeps the arithmetic decoder's state in registers, where the
  time goes when there are many bits. The pictures are the same to the bit.
- **Drawing** looks its colours up with fewer instructions.

By a count of instructions under qemu, millions of cycles for a picture in the heaviest two
seconds of five films, decoding and drawing, without what waiting for the memory costs
(at 24 pictures a second there are 41 of them, for everything):

| | before | now |
|---|---|---|
| 1 | 47.4 | 35.6 |
| 2 | 39.6 | 31.1 |
| 3 | 35.0 | 27.3 |
| 4 | 33.0 | 26.4 |
| 5 | 28.8 | 23.3 |

At the end of a film the program says in the player's log how many pictures were left out,
how many came too late and how many it could keep ready.

## ffmpeg

`sh plugins/video/ffmpeg.sh ffmpeg-7.1.5.tar.xz` puts headers and libraries into
`ffmpeg-plugin`, which is not kept in the sources; without it `make plugins-device` leaves
this plugin out. The script puts `ffmpeg-r1.patch` over it, which is under the LGPL as well. For the computer the system's own ffmpeg is taken (pkg-config). It is under
the LGPL 2.1 or later (`LICENSE.txt`); none of its GPL parts is switched on. The program is
linked with it statically: to put another ffmpeg into it, run the script with that one and
`make plugins-device`.

## Trying it

- `tests/film_shelf_test.c` has files named in all the ways people do and says what belongs
  together; `tests/film_pages_test.py` says what the list shows for a card with some of them
  watched. Both take a second.
- `tests/film_make.c` makes films with a number on every picture, a white one and a beep at
  every second; `tests/film_probe.c` plays one without the player and measures how far
  picture and sound are apart.
- `tests/film_speed.c` tells what decoding and drawing one picture costs.
- `tests/film_words.c` holds every function of the patch against ffmpeg's own plain C. It
  wants a patched source tree, which `ffmpeg.sh` leaves in its second argument, and a
  `libavcodec.a` built without the patch: `mipsel-rockbox-linux-gnu-gcc -O2 -DHAVE_AV_CONFIG_H
  -I<tree> -march=mips32r2 -mplt <tree>/libavcodec/mips/h264_words.c tests/film_words.c
  <plain>/libavcodec.a <plain>/libswresample.a <plain>/libavutil.a -lm -lpthread`, and then
  `qemu-mipsel -L <sysroot>`.
- `SONIX_UI_TEST_PLUGINS_OWN=video tests/run_graphite_ui.sh OUT` goes through all of it on
  the player's screen.
