# Games consoles

What the emulators have in common. A plugin brings a machine (`console_t`): it loads a
file, runs a picture's worth of time, draws, saves. The rest is here.

| file | what it does |
|---|---|
| `console.c` | the game: the cross and the buttons, the menu, the pace, leaving out pictures |
| `picture.c` | the machine's picture at the size of the panel, standing or lying, with TV lines |
| `games.c` | the page: the list, its letters and search, the last ones played, the settings |
| `settings.c` | what can be set, declared once for the page and the menu over the game |
| `zip.c` | the one game in a `.zip` |
| `texts.h` | what they all say, in every language of the player |

Fingers on the glass and a Bluetooth gamepad go together. The first press on a pad takes the
buttons off the glass, a touch brings them back. A pad's Home, or Select and Start at once,
opens the menu, which the pad drives as well.

The sound card gives the pace: a picture is not begun before the player has taken the
sound of the one before. When too little sound is on its way the picture is run and not
drawn, four in a row at most, so a heavy game loses pictures and not its speed.

## The machines

| plugin | core | from | licence |
|---|---|---|---|
| `gameboy` | Gearboy | `drhelius/Gearboy` `542f60b7` | GPL-3.0-or-later |
| `nes` | QuickNES | `libretro/QuickNES_Core` `a3bcb8f7` (`nes_emu/`, `tools/`) | GPL-2.0-or-later, parts LGPL-2.1-or-later |
| `megadrive` | PicoDrive | `libretro/picodrive` `dbdec263`, with `digital-sound-antiques/emu2413` `a2dfc20f` | its own, **non-commercial**; emu2413 MIT |
| `snes` | Snes9x 2005 | `libretro/snes9x2005` `a79dfe90` | its own, **non-commercial** |

The last two may be given away and not sold, and their sources have to go along: these
folders are those sources.

What was changed in them, marked `sonix`:

* `nes/core/Nes_Mapper.c`, `.h`: the MMC1 does not take a write that comes right after
  another, as the chip does not (Bill & Ted's Excellent Video Game Adventure).
* `snes/core/libretro.c`: sound at 44100 Hz instead of 32040.
* `gameboy/core`: what runs beside the processor is brought up to date when something
  asks or is due, not after every instruction; `../gameboy/README.md` tells which files.

Nothing in PicoDrive. It wants zlib and an unzip for reading `.zip`
files by itself; `megadrive/shim/` stands in for them, as `gameboy/miniz/` does for
Gearboy. All of PicoDrive is built, though only the Mega Drive in it is used: it does not
come apart cleanly. Its largest file is compiled with the flags its makers give, or the
compiler is at it for tens of minutes.

Snes9x 2002, which is older and a little faster, was tried on the same 779 games: one
crashed, one hung, and it saved a tenth of the time.

## Trying many games

`make probes` builds every machine without a player (`../tests/console_probe.c`), to run
a game as fast as the computer goes and write its last picture and what it cost;
`make probes-device` builds the same for the player's processor, for qemu.
`../tests/console_roms.py` makes small cartridges of our own for the scenarios.
