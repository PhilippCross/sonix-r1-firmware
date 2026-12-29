# Boot splash (the picture shown while the player starts)

The player does not draw it.  `/etc/init.d/S11jpeg_display_shell` runs before
anything is mounted read-write, reads seven bytes of raw NAND, and shows one
of three files:

```sh
theme=$(nanddump -q -s 0x20000 -l 7 /dev/mtd5 -a)
if   [ "$theme" == "theme:1" ]; then cmd_jpeg_display /etc/logo1.jpeg
elif [ "$theme" == "theme:2" ]; then cmd_jpeg_display /etc/logo2.jpeg
else                                 cmd_jpeg_display /etc/logo.jpeg
fi
```

So the choice lives in three places at once, and a change has to agree with all
of them:

| file | shown when | our image |
|---|---|---|
| `/etc/logo.jpeg`  | no marker, or an unreadable one | HiBy on pale blue (stock `logo.jpeg`) |
| `/etc/logo1.jpeg` | marker `theme:1`, light theme | HiBy on pale blue |
| `/etc/logo2.jpeg` | marker `theme:2`, dark theme | HiBy on black |

The images are the stock firmware's own, taken from `r1_original.upt`
(`etc/logo.jpeg` md5 5b521c44..., `etc/logo1.jpeg` md5 f3f73f06...), and they
ship through `sonix-packer/assets/R1/etc/`.  The panel is 480x800; the stock
`logo2.jpeg` is 480x720, which is why the black image here is stock `logo1`
rather than stock `logo2`.

Who writes the marker: `src/system/device/bootlogo.c`.  It writes on a theme
toggle and once more during `theme_init`, so a unit that was flashed over, or
whose settings came from another player, points at the right variant on its
next boot.  The write is skipped when the marker already agrees - NAND blocks
do not erase forever - and it happens on a worker thread because
`flash_erase` is slow enough to look like a freeze.

History: the image used to carry one dark "Rekkod MOD" picture for all three
files, so the splash stopped following the theme.  That set is kept in
`sonix-packer/alt-splash/rekkod/` and can be copied back; see
`sonix-packer/alt-splash/README`.
