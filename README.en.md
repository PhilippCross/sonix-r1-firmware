# Sonix Player rekkod-mod for the HiBy R1

[Русский](README.md) · **English**

**Music from the card, streaming, Bluetooth DAC, USB DAC, video and retro games in one small player**

**[Download](https://github.com/PhilippCross/sonix-r1-firmware/releases)** · [New in 1.6](#new-in-16) · [Plugins](#plugins) · [Features](#the-full-list) · [Screenshots](#screenshots) · [Installation](#installation) · [Source code](#source-code)

<p align="center"><img src="screenshots/1.6/en/tour.gif" width="500" alt="Sonix Player rekkod-mod on the HiBy R1"></p>

Open-source firmware with an interface of its own for the HiBy R1. The cover follows your finger, the mini player pulls up to the full screen, and the buttons you need sit in the quick settings. The player also works as a DAC: for a phone over Bluetooth and for a computer over USB. With plugins it shows films, runs games and keeps count of what you listen to.

## New in 1.6

> The player can update itself: "Settings → System → Update firmware → Check for updates". Game Boy and the metronome are plugins now: after updating from 1.5 install them once from the catalogue; saves and settings stay.

<p align="center"><img src="screenshots/1.6/en/new.gif" width="500" alt="Plugins, games, video, statistics and new colours"></p>

- **Plugin catalogue.** New functions are installed to the card right on the player and take no room in the firmware.
- **Video player.** MP4, AVI and MKV from the card, subtitles, resumes where you stopped, episodes gathered into series.
- **Retro games.** Game Boy, NES, Mega Drive and SNES with save states.
- **Bluetooth gamepads.** They work in games and films, and the on-screen buttons step aside.
- **Statistics.** How much, what and when you listened, with a portrait of you as a listener and achievements.
- **Covers and tags.** "Find cover" right in the player's menu, tags edited on the player itself, garbled Cyrillic repaired.
- **Headphone test.** Sides, phase, frequencies, bass, balance and noise.
- **Spotify.** A plugin as well; needs Premium.
- **24 tiles** on four pages of the home screen.
- **15 accent colours**, each with a shade of its own for the dark and the light theme.
- **Saved music laid out your way**, by artist or by album, with a ring in the status bar for the progress.

## Why try it

- **Bluetooth DAC.** A phone or a laptop sends the music, and it plays through the DAC and the amplifier of the R1. LDAC is received too.
- **USB DAC.** The player becomes the sound card of a computer: 32 to 384 kHz, 32 bits, DSD.
- **Streaming without a phone.** Yandex Music with My Wave, Zvuk, Tidal, Qobuz, your own Subsonic or Navidrome server, podcasts and internet radio.
- **Sound for your headphones.** A 10-band equaliser, a parametric EQ, AutoEQ and Equalizer APO profiles, MSEB, crossfeed, ReplayGain, DAC filters.
- **Gestures.** Swipe the cover to change the track; the neighbouring covers are loaded in advance.
- **An interface to your taste.** Two looks for the tiles, two for the Now Playing screen, dark and light themes, nine palettes, 15 accent colours or the colour of the cover.
- **Large text.** Three text sizes and 12 languages.
- **Plugins.** Video, emulators, covers and tags, a headphone test, listening statistics, a metronome and Spotify, only if you want them.
- **Audiobooks, podcasts and reading.** Chapters, bookmarks, speed from 0.5 to 2×, offline books from Yandex Music and Zvuk, an EPUB reader.

## Plugins

The Plugins tile on the home screen opens the catalogue. The player takes the list and the files from this project's page, checks the signature and puts the plugin on the card. Each one can have a tile of its own.

| Plugin | What it does | Where the files go |
| --- | --- | --- |
| Video | MP4, AVI and MKV films, `.srt` subtitles | `Video` |
| Game Boy | Game Boy and Game Boy Color games | `Games/GB`, `Games/GBC` |
| NES | NES and Famicom games | `Games/NES` |
| Mega Drive | Sega Mega Drive and Genesis games | `Games/MD` |
| SNES | Super Nintendo and Super Famicom games | `Games/SNES` |
| Tags | finds covers and lyrics, edits tags, repairs garbled Cyrillic; needs firmware 1.6.2 | — |
| Headphones | six sounds to check headphones with | — |
| Statistics | how much, what and when you listened | — |
| Metronome | 30 to 250 beats a minute, accents, tap tempo | — |
| Spotify | the Spotify catalogue, needs Premium | — |

There are no games or films inside: bring your own files.

**Video**

<p align="center"><img src="screenshots/1.6/en/video.gif" alt="The video player with subtitles"></p>

Best of all is video as made for the PSP: 480 × 272, H.264 or MPEG-4, AAC sound. The processor of the player is a weak one, so large pictures and high bitrates are beyond it.

A series is a folder inside `Video`: `Video/Name/01.mp4`, with folders for its seasons if you like. Files in no folder that have the same name and different numbers are gathered by the player itself. It remembers how many episodes you have seen, puts the one to go on with on the first line, and offers the next one when an episode ends.

**Games**

<p align="center"><img src="screenshots/1.6/en/games.gif" width="500" alt="Mega Drive and SNES"></p>

Hold the player upright or on its side. There are save states, and the games' own saves are kept in `Games/Saves`. A Bluetooth gamepad connects the way headphones do: "Settings → Bluetooth". If its buttons are mixed up, set them up again on the player itself.

**Covers and tags**

![Covers and headphones](screenshots/1.6/en/covers.png)

"Find cover" is in the menu of a track, on the Now Playing screen and in lists, and in the menu of an album. The plugin searches Deezer and iTunes; the picture you choose goes into the album's folder and shows up in the player at once. "Find lyrics" in the same menu looks for the words of a song on LRCLIB, line by line where it has them so; on the plugin's page lyrics can be found for a whole folder or for the whole card at once. Tags can be edited for one track or a whole folder, and filled in from the internet or from the names of files.

**Statistics**

<p align="center"><img src="screenshots/1.6/en/stats.gif" width="500" alt="Listening statistics"></p>

A week, a month, a year and all time: artists, albums, tracks, your favourite hours, records and a review of the year. Everything is counted on the player and sent nowhere.

How plugins work and how to write one is in the [guide](docs/guides/PLUGINS.md) (in Russian).

## The player as a DAC, with and without a wire

<p align="center"><img src="screenshots/1.6/en/dac.gif" width="500" alt="Bluetooth DAC and USB DAC modes"></p>

**Bluetooth DAC**: your favourite wired headphones and a phone without a headphone jack work together again.

- The source can be a phone, a tablet or a computer.
- The screen shows the codec, the sample rate, and the title and artist if the source sends them. The codec can be changed right on this page.
- The side buttons of the player control the music on the phone: pause, next and previous track.

**USB DAC**: an external sound card that is always with you.

- Connect the cable and turn the mode on. The computer picks the sample rate, the player shows it.
- Charging from the computer can be turned off in this mode.
- It works the other way round too: an external USB DAC or USB-C headphones connect to the player.

Both modes can have tiles on the home screen, and the USB DAC is in the quick settings as well.

## Two looks of the Now Playing screen

<p align="center"><img src="screenshots/1.6/en/looks.gif" width="500" alt="The extended and the minimal Now Playing screen"></p>

**Extended** shows the whole cover, shuffle, repeat and the next track. **Minimal** leaves the cover from edge to edge and only what matters. The look changes at once in "Settings → Appearance", without a restart. The look of the tiles is chosen there separately.

## A library that is a pleasure to browse

<p align="center"><img src="screenshots/1.6/en/library.gif" width="500" alt="The library and the cover carousel"></p>

Tracks, albums, artists, genres, years and folders. One search over the card and the connected services. M3U playlists, CUE, favourites, history, and a queue where a removal can be undone. For those who choose music with their eyes there is a carousel of covers.

## The full list

<details>
<summary><b>Show the list</b></summary>

**Music on the card**

- Formats: FLAC, ALAC, WAV, AIFF, CAF, APE, WavPack, MP3, AAC/M4A, Ogg Vorbis, Opus, DSD (DSF and DFF).
- DSD over DoP or converted to PCM.
- Gapless playback, crossfade from 1 to 12 seconds, ReplayGain by track or by album.
- Shuffle and repeat are separate switches, and the order survives a restart. Albums can be shuffled too.
- "Play next", "Add to end of queue", moving tracks, listening history.
- Lyrics from LRC files and a search through LRCLIB.

**Streaming**

- Yandex Music: My Wave, liked tracks, playlists, albums, search, saving to the card.
- Zvuk: its endless mix with settings of its own, collection, search, audiobooks, podcasts, saving to the card.
- Tidal and Qobuz: catalogues, albums, playlists, favourites, choice of quality.
- Subsonic and OpenSubsonic: your own library, on Navidrome for example.
- Podcasts: search, subscriptions, downloaded episodes, your own RSS feeds, OPML import.
- Internet radio: a directory of stations, favourites and a list of your own.
- Saved tracks go where you want them: a folder of your choice, all together, by artist or by album.

**Sound**

- A 10-band equaliser with presets of your own.
- A 10-band parametric EQ with a graph and import of AutoEQ and Equalizer APO profiles.
- MSEB, stereo width, balance, crossfeed.
- DAC filters, NOS, DRE, gain, a line out with a fixed level, a volume limit.

**Connections**

- Bluetooth DAC: sound from a phone or a computer, LDAC included.
- USB DAC for a computer: 32–384 kHz, 32 bits, DSD.
- Bluetooth headphones: choice of codec, LDAC with a fixed or an adaptive bitrate.
- Output to an external USB DAC and to USB-C headphones.
- Bluetooth remotes and headphone buttons: pause, next, previous, volume.
- AirPlay and DLNA: music to the player over the home network.
- File transfer over Wi-Fi from a browser, USB storage, control from a phone with SonixLink.

**Books**

- Audiobooks with chapters, bookmarks, a speed of 0.5–2× and a place of its own for every book.
- The Continue tile brings you back to the book with one tap.
- An EPUB reader with contents, bookmarks, text size and themes.

**Interface**

- Up to 24 tiles on four pages, to add, remove and move about.
- Quick settings: up to 16 buttons of your choice, brightness, the names of the network and the headphones, a way into the settings. They open in the Bluetooth DAC and USB DAC modes too.
- One sleep timer for music, books, podcasts and radio.
- Side buttons to remap, screenshots, a charge limit from 80 to 100%.

**And more**

- [Plugins](#plugins): a video player, covers and tags, a headphone test, listening statistics, a metronome, Spotify, and Game Boy, NES, Mega Drive and SNES emulators. Bluetooth gamepads work in games and films.
- A file manager and an image viewer.

</details>

## Screenshots

![Home screen and quick settings](screenshots/1.6/en/home.png)

![Plugins](screenshots/1.6/en/plugins.png)

![Listening statistics](screenshots/1.6/en/statistics.png)

![Now Playing](screenshots/1.6/en/player.png)

<details>
<summary><b>More screenshots: colours, gamepad, sound, music, settings</b></summary>

![Colours and themes](screenshots/1.6/en/colours.png)

![Tiles, gamepad and saved music](screenshots/1.6/en/gamepad.png)

![Sound, Bluetooth DAC and USB DAC](screenshots/1.6/en/sound.png)

![Music and streaming](screenshots/1.6/en/music.png)

![Connections and settings](screenshots/1.6/en/settings.png)

</details>

## Gestures

- **The cover in the player:** swipe left for the next track, right for the previous one.
- **Mini player:** pull up to open the player, swipe left or right to change the track, hold and drag to seek.
- **Full player:** pull down to close it, swipe up from the lower part for the home screen.
- **Top edge of the screen:** pull down for the quick settings, pull their handle further for all the buttons and "Edit" for their order.
- **A track in a list:** swipe right to play it next, left to add it to favourites.
- **Left edge of the screen:** swipe right to go back.
- **Hold** a track, an album, a folder or a tile for a menu of actions.

## What's new

**1.6.2**

- A plugin catalogue on the home screen, everything is installed to the card right on the player.
- A video player, listening statistics, NES, Mega Drive and SNES emulators, Spotify.
- Game Boy and the metronome are plugins now too. After the update install them once from the catalogue; settings and saves stay. Game Boy now takes half the processor time.
- "Find cover" in the menu of a track and of an album, through the Tags plugin.
- The Tags plugin: edit the tags of a track or a folder, fill them in from the internet, find albums without covers, repair garbled Cyrillic.
- The Headphones plugin: sides, phase, all frequencies, bass and rattle, balance, noise.
- Bluetooth gamepads for the emulators and the video player.
- "Saving tracks": a folder of your choice, a layout by artist or by album, a progress ring in the status bar.
- 24 tiles on four pages instead of 18.
- 15 accent colours instead of 7.
- The home screen and the lists under the mini player take less of the processor to draw.
- In the outlined themes the frame of the mini player and of the menus is no longer cut at rounded corners.

**1.5.6**

- Playlists and liked tracks of Yandex Music and Zvuk are saved to the card as a whole.
- "Delete track" is the last item of the player's menu, with a confirmation.
- Radio: the lists of stations no longer wait for a silent server.
- The quick settings close with a swipe up anywhere on the screen.

Earlier versions are listed on the [Russian page](README.md#что-нового).

## Installation

1. Make sure that yours is a HiBy R1, and back up what matters on the card.
2. Download **r1.upt** from [Releases](https://github.com/PhilippCross/sonix-r1-firmware/releases) and copy it to the root of the microSD card. Do not rename the file.
3. Eject the card safely and put it into the player.
4. Charge the player and start the update from the card. In Sonix it is "Settings → System → Update firmware".
5. Do not turn the player off until it has finished.

From 1.5.4 on, the player downloads the next versions by itself: "Settings → System → Update firmware → Check for updates".

The language is chosen in "Settings → Language".

## Good to know

- The firmware is for the HiBy R1 only. Do not install it on other models.
- Yandex Music, Zvuk, Tidal and Qobuz need an account of your own, and some functions a subscription.
- Versions before 1.5.4 can only be updated with the file on the card.
- The system underneath is HiBy OS 1.6 with the Sonix kernel.
- Spotify is not a part of the firmware: its engine is a separate plugin on the card. Spotify Premium is needed. Signing in and playing with a real account have not been tested yet.
- Gamepad support has not been tested with real gamepads yet. Tell us whether yours works, and its model.
- The GIFs and screenshots come from the PC build with a demo library: the artists, covers and statistics are made up, the film was drawn for this page, and the emulators show the project's own test game. The interface on the player is the same, though the speed of the animations may differ.

## Source code

All the code of the project is in this repository. The keys of the streaming services are not: without them the firmware builds, but some of the services are turned off.

- [DEVELOPMENT.md](DEVELOPMENT.md): how the project is put together.
- [FEATURES.md](FEATURES.md): a reference of the features.
- [SOBRAT-IZ-ISHODNIKOV.md](SOBRAT-IZ-ISHODNIKOV.md): how to build the PC version and the firmware (in Russian).

## Authors and licence

The project is based on [rekkod-mod](https://github.com/Rekkod-Tree/sonix-player-rekkod-mod) and [Sonix Player](https://github.com/Jepl4r/sonix-player), licence [GPLv3](LICENSE). Thanks to the authors of Sonix, Rekkod, Tartarus6, noisetta, endgame47, hkhrithik007 and everyone who helps with testing.
