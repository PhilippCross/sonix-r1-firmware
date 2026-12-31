# Game Boy

The emulator as a plugin. `page.c` is its list of games, `play.c` the game; both are
mostly `../console/`. The settings and `Games/Saves` are those the emulator had when it
was a part of the firmware.

| path | what | licence |
|---|---|---|
| `core/` | [Gearboy](https://github.com/drhelius/Gearboy) by Ignacio Sanchez, its `src/` at commit `542f60b7`, made faster here, see below | GPL-3.0-or-later |
| `core/audio/` | Blargg's `Gb_Snd_Emu`, carried by Gearboy | LGPL-2.1-or-later |
| `miniz/` | **not** miniz: a stand-in, see below | public domain (the original) |
| `gbcore.h`, `gbcore.cpp` | the gate between `play.c` and the core (C++) | as the rest of the project |
| `*-Database.dat`, `names.py` | what cartridges are called, by the CRC-32 of the file; the build makes `names.bin` of it | as robloach/libretro-dats has them |

The core makes 160x144 points of RGB565, and three times that is this panel's width.
`GB_FRAME_MAX_PIXELS` is 256x224 all the same: Gearboy does the Super Game Boy too, and a
cartridge made for it switches it on. `gb_core_create()` turns it off; the buffer has the
room regardless.

Gearboy wants miniz for the CRC-32 it knows some cartridges by, and for reading `.zip`
files. `miniz/` has the real CRC-32 and a reader that always answers "not a zip";
`../console/zip.c` does the unpacking.

`-DPERFORMANCE`, Gearboy's own switch, is off: with it the processor runs 75 cycles
before the picture and the sound are brought up to date, and effects within a line break.

## What is changed in the core

Each file that is changed says so at its top: `GearboyCore`, `Memory`, `Processor`,
`Video`, `Input`, `MBC3MemoryRule` (`.h`, `.cpp`, `_inline.h`) and `opcodes.cpp`.

As it comes, the core brings the timers, the serial port, the picture, the sound, the
buttons and the cartridge's clock up to date after every instruction. Here they are left
behind and catch up when it matters: when one of them is to do something the processor
notices (`Due()` of each says in how many cycles), and when the processor reads or writes
what depends on them (`Memory_inline.h`). So the processor runs tens of instructions at a
time by itself, and a halted one sleeps until the next event in one step.

Also, a line of background is drawn in as long a piece as is due, not four points at a
time, and `play.c` enlarges two points at once.

What is seen and heard is the same to the last bit. To check a change of the core, build
the probe of before and of after (`make -C .. probes`) and compare the last column of
`PROBE_SUM=1 PROBE_FRAMES=6000 gameboy_probe <game>`, the sum of every picture and sound:
1114 games agreed. It takes about 0.6 of the time it took.
