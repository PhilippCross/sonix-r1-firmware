# Features

## The Bluetooth receiver, the shade, series (1.6.3-beta1)

- **The receiver loses less.** An output that went away, headphones switched off or a DAC pulled
  out, is looked for again, from twice a second down to every four seconds, and the sound goes
  on by itself. Reading the radio waits 200 ms at most, so leaving is at once; a page left and
  entered again quickly begins anew and does not play what was left over; a phone that changes
  its rate between two tracks opens the output on the new terms.
- **And asks less.** The daemon is asked when it has signalled that something changed, and every
  ten seconds to be sure; before it was several requests every quarter of a second. Which
  player on the phone has the title is remembered until that one goes away. The page writes a
  label only when its text is another one, and the list of codecs comes from what is known.
  `tests/btreceiver_test.c`, `tests/btstack_protocol_test.c`, `tests/audio_external_recovery_test.py`.
- **The shade opens everywhere**: in the receiver, in the USB DAC and in Wi-Fi transfer as well.
  What would break the mode it is opened in is faint and says to leave the mode first.
- The Wi-Fi button has the name of the network under it and Bluetooth that of the headphones,
  as long as they are connected.
- **Edit** at the bottom of the shade pulled all the way down opens the order of its buttons.
- The page behind it darkens in six steps and only where the shade does not lie, which is a
  quarter to a third less work for each picture of its way. `SONIX_UI_TEST_SHADE`.
- **Video 1.2.0: series.** A folder of films is a series, in `MP_ROOT` as well; films in no
  folder that are called the same and have different numbers are gathered into one, which can
  be switched off. The list has what was begun, the series with how many parts were seen,
  and the other films. A series begins with the part to go on with, the first of the next
  season after the last of this one. At the end of a part the next one is offered; nothing
  begins by itself. A film left at its credits counts as seen. Up to 1500 films, 600 before.
  `tests/film_shelf_test.c`, `tests/film_pages_test.py`, `SONIX_UI_TEST_PLUGINS_OWN=video`.
- Going back from a plugin's page where something was changed makes all the pages before it
  anew, not only the last one.
- None of this has been tried on a real player yet.

## Plugins (1.6.1)

- What the firmware has no room for lives on the card. The "Plugins" tile opens the catalogue:
  the player reads the list from the project's page on GitHub and installs, updates and
  removes from there. Every plugin can have a tile of its own on the Home screen, sixteen at
  most; a tile whose card is out waits for it.
- Two kinds: programs with pages of their own, which the player draws in its own look, and
  engines behind a section that is already in the firmware (Spotify's).
- The list and every package are signed (Ed25519); the firmware holds the public half of
  the key. A forged list is dropped, a package has to match the list, and the files are
  checked against the signed list again before a plugin is started.
- A plugin runs for one page at a time, with limits on time, memory and output, and gets a
  folder of its own for its data. Removing it takes both.
- [docs/guides/PLUGINS.md](docs/guides/PLUGINS.md): for the listener, and how to write and
  publish one. `tests/plugins_test.py`, `SONIX_UI_TEST_PLUGINS`.

## The project's own plugins (1.6.1)

- A plugin may have a screen of its own: a program that draws into memory it shares with the
  player, has all fingers, the side buttons and the sound until it ends. When it dies or
  hangs, the player goes on. A track is paused when the program's first sound is to be
  played, not before. `src/system/plugins/pluginscreen.h`, `plugins/sdk/sonix.h`.
- **Game Boy** left the firmware and does about half the work it did, with the same picture
  and sound in 1114 games. **NES**, **Mega Drive** and **SNES** came beside it. All of them
  can be held upright and lying, keep the cartridge's own saves and states in `Games/Saves`,
  and read .zip files; the list has the last games played on top.
- **Video**: MP4, AVI and MKV up to 1280 x 720, at their best as a PSP has them. The sound is
  the clock and has a thread of its own; when the processor is not enough it is the picture
  that gives something up. Up to a second of pictures is kept ready, so that a scene that
  takes longer to decode than to show is over before it shows, and H.264 is decoded by code
  written for this processor. Subtitles from the file or from an .srt; the list goes on with
  what was begun and with the next part of a series.
- **Statistics** of what was listened to: by day, month and year, by hour of the week,
  artists, albums, genres, records of one's own. They come from a log the player keeps
  only while a plugin asks for it, and which goes nowhere.
- **Metronome**, with its settings and its place on the Home screen taken over.
- `make plugins`, `make plugins-device`; `SONIX_UI_TEST_PLUGINS_OWN`,
  `tests/console_probe.c`, `tests/film_probe.c`. None of them was measured on a real player
  yet.

## Covers, tags, headphones (1.6.2)

- **Find cover** in the menu of a track, in the player and in lists, and of an album: the
  plugin **Tags** searches Deezer and iTunes for it, shows what there is, and puts the
  chosen one into the album's folder, or into the files where a folder holds several albums.
  The player shows it at once, without a scan of the card.
- **Tags** also edits title, artist, album, year, genre and numbers of a track or of a whole
  folder, fills them in from the internet or from the names of files, finds all albums
  without covers, and turns "Ïàðóñà" back into Russian. FLAC, MP3, M4A, Ogg, Opus, APE, WavPack,
  WAV, AIFF, DSF. A write that is cut off anywhere leaves the file as it was, or is undone
  when the plugin is opened next. `tests/tags_test.py`, `SONIX_UI_TEST_PLUGINS_OWN=tags`
  with `tools/covers_mock.py`.
- **Find lyrics** (Tags 1.1.0) in the menu of a track: what LRCLIB has, recordings of the same
  length first, a look at the words before they are saved as `<track>.lrc`; words of a
  recording of another length are saved without their times. For a folder or for the whole card
  all tracks without lyrics are found and looked up one after another; only those are taken
  whose artist and title are the same. `tests/tags_words_test.py`.
- **Headphones**: left and right, phase, all frequencies, bass, balance of the sides, noise.
  `tests/phones_test.c`, `SONIX_UI_TEST_PLUGINS_OWN=phones`.
- For plugins: lines of their own in the menu of a track (`track`), pictures from an address
  and in a grid, buttons, lines to type into, more time for long work, and a word to the
  player about files they have changed.
- None of this has been tried on a real player yet.

## Gamepads (1.6.1)

- A gamepad is paired where headphones are, and drives the programs with a screen of their
  own: the emulators with the menu over the game, and the film. Fingers go on working; the
  buttons on the glass go away when the pad is used first.
- The kernel takes all of them by one general driver, which only counts buttons. What each
  number means is known for Sony's, Microsoft's, Nintendo's and 8BitDo's pads and for those
  that count like them; the cross may be an axis, a hat or four buttons, the left stick does
  as well. A pad that counts otherwise is taught on its page: Bluetooth, "Gamepad buttons",
  which also shows what is pressed. That is kept for each model.
- `src/system/input/gamepad.h`, `src/gui/bluetooth/gamepadpage.c`, `SONIX_PAD` in
  `plugins/sdk/sonix.h`; `tests/gamepad_test.c`, `SONIX_UI_TEST_PLUGINS_OWN=gamepad`. Tried
  with made-up pads only, not with a real one. One player at a time; the player's own pages
  do not listen to it.

## Spotify, as a plugin (1.6.1)

- The engine (librespot 0.8.0, one static file of 5.6 MB) is installed on the card from
  "Plugins"; with it Spotify is among the services of Streaming. Liked songs, playlists,
  search, playback with covers and ReplayGain. Premium is required, nothing is saved for
  listening offline.
- Signing in is done from the phone: the player shows up among the devices of the Spotify
  app, and choosing it there passes the sign-in on. No password is typed on the player.
  The page says what it waits for, what went wrong, and tries again on a press; leaving it
  calls the sign-in off. A `spotify-credentials.json` made on a computer still works.
- The exchange with the phone and the announcing on the network are the engine's own, over
  IPv4: the player's kernel has no IPv6, which librespot's needs.
- "Leave" ends playback, the engine and the sign-in, and clears what was browsed.
- A card that the system mounted without leave to run programs is remounted with it, or no
  plugin would start.
- [docs/guides/SPOTIFY.md](docs/guides/SPOTIFY.md). `SONIX_UI_TEST_SPOTIFY`,
  `SONIX_UI_TEST_SPOTIFY_SIGNIN` with `tools/spotify_mock.py`; `spotify-engine/check.py`
  asks a built engine from outside. A real Premium account has not been tried.

## Where music from the services is saved (1.6.1)

- "Saving tracks" in the settings: the folder of the card everything goes into (`Music`
  at first; chosen from the folders there are, a new one can be made on the spot), and
  how tracks are laid out in it, each service in a folder of its own:
  together, `Music/yandex/<Artist> - <Title>.flac`;
  by artist, `Music/yandex/<Artist>/<Artist> - <Title>.flac`, the first of them when
  there are several; or by album, `Music/yandex/<Artist>/<Album (Year)>/01 - <Title>.flac`.
  An example of the path is under the choice.
- A list keeps its folder. With "A folder for a playlist" off its tracks are laid out
  like the others, and the order is kept as a playlist of the player's own.
- An album saved whole is always `<Artist>/<Album (Year)>`. What was saved before stays
  where it is and is known as saved. The page says so when the library's scan is limited
  to folders the chosen one is not in; the folders of the audiobooks and the podcasts
  cannot be chosen.
- A ring in the status bar fills while anything is being saved -- a track, an album, a
  list, a book, all of it together -- closes at 100 % and goes away. It never turns back.
- `tests/saveplan_test.c`, `SONIX_UI_TEST_SAVE_LAYOUT`.

## Lists of Yandex Music and Zvuk on the card (after 1.5.5)

- Liked tracks and playlists of both services, and Yandex Music's chart and all tracks
  of an artist, have a button beside the queue's that saves every track of the list
  into a folder of its name: `Music/yandex/<Playlist>/<Artist> - <Title>.flac` or
  `.mp3`, `Music/zvuk/...`. It asks first, naming the number of tracks and the folder;
  while the list is being saved it is lit, and pressed again it offers to stop. What
  was saved stays.
- The files carry their tags and their cover in themselves. `<Playlist>.m3u8` in the
  folder keeps the order, and Files shows the folder in it. Saved once more, a list
  fetches only what is new.
- A track already on the card -- by itself, with its album, with another list -- is
  copied, not fetched. Two different tracks of one name get the service's number after
  it. What the service does not give is passed over; five failures in a row, or less
  than 150 MB left on the card, end the saving.
- "Save to card" in a track's menu puts the file straight into `Music/yandex` or
  `Music/zvuk`, no folder of its own. Albums keep `<Artist>/<Album (Year)>/` in there.
- What was saved before stays in `Music/Yandex Music` and `Music/Zvuk` and is still
  known as saved.
- Tidal, Qobuz and Subsonic have no saving to the card at all, so no button either.
- `SONIX_UI_TEST_SAVE_LIST=yandex|zvuk`, `tests/streamsave_test.c`. Tried against the
  simulator's stand-ins only, not against the services.

## Deleting the playing track (after 1.5.5)

- The last line of the player's menu deletes the file from the card, after a question
  that names the track. The next one of the queue plays on. Not offered for streams,
  podcasts, books, and tracks of a cue sheet, whose file holds the others too.
  `SONIX_UI_TEST_DELETE_TRACK`.

## The control centre closes from anywhere (after 1.5.5)

- A swipe up below the card takes it away as one on the card does, and the card
  follows the finger. A tap beside it still closes it. `SONIX_UI_TEST_SHADE`.
- The darkening under the card keeps to its edge; it was a frame behind and left a
  bright strip while the card went up.

## Radio lists that took a minute (after 1.5.5)

- The catalogue's servers were asked one after another, twelve seconds each, and two of
  the names are one machine: with one of them silent a list took up to 72 seconds.
  Now the next one is asked when the one before has been silent for 2.5 seconds, and
  the first answer wins; a list that was seen before is shown from the card at once,
  and renewed behind it when it is over a day old; after five seconds the page says
  that the server is slow; when none answers it stops after about twelve with a
  Retry, and never waits longer than 24. `SONIX_UI_TEST_RADIO`, `tests/radiodir_test.c`.

## Changing the language (after 1.5.5)

- Some headings stayed in the language before the last. The page of tiles wrote its
  captions again from a translated copy (since 1.5), and a word that two strings share
  in one language was taken for the wrong one of them in the next. A label now keeps
  which string it shows, and the example of a folder on the podcasts' empty page is
  written anew. `SONIX_UI_TEST_LANGUAGE_CHANGE=<language>` walks over 200 pages there
  and back.

## My wave of Zvuk (after 1.5.4)

- Zvuk's page begins with "My wave" ("Мой поток"), the account's endless music, and
  its settings. A tap starts it; while it plays, the same tap opens the player, and
  over other music it asks first. It has a tile for the home screen and a line in the
  sheet of a held Zvuk tile.
- The settings are those of zvuk.com: the mood as a point between energetic, cheerful,
  sad and calm, rare or popular tracks, any of eleven genres, and the language or no
  lyrics at all. "Apply" keeps them and starts a playing wave over; left any other
  way, the page changes nothing. They stay on the player: the account holds none.
- More tracks are asked for when two are left, and what the queue already has is
  dropped. When the settings find nothing more, tracks heard longest ago come round
  again rather than the music stopping; when they find nothing at all, the list says so
  and what was playing goes on.
- A finger that starts on the mood's square never turns into the swipe back.
- A list of Zvuk or Yandex Music started over another one no longer gets a track of the
  old list at its end while its first track is being fetched.
- The request was read from the site's own page and tried against the simulator's
  stand-in only (`SONIX_UI_TEST_ZVUK_WAVE`, `tests/zvuk_wave_test.c`), not against the
  service.

## Rearranging the tiles (after 1.5.4)

- In the rearranging mode the tiles are really laid out smaller instead of being
  scaled while they are drawn, and cast no shadow. A frame of it costs what a frame
  of the page at rest does: on the desktop build 5.3 -> 0.5 ms for the step back,
  1.7 -> 0.2 ms for a carried tile, 4.8 -> 0.6 ms for a page being turned
  (`SONIX_UI_TEST_TILE_EDIT=bench`). Names are fitted to the smaller tile as they are
  to the full one, and stay sharp.
- The tile in the hand and the one it will change places with are both outlined.

## What the interface costs (after 1.5.4)

- Every page was measured, moving and opening (`tests/ui_speed.sh`), on the desktop
  build. The mean over them is 7 % less a frame, and most where there was most: the
  queue dragged 0.98 -> 0.75 ms, a page sliding to an album 0.76 -> 0.59, to the queue
  0.55 -> 0.46. The hitch before a page moves is shorter: the player opens in 0.35 ms
  for 1.50 and closes in 1.70 for 2.78, Albums in 3.9 for 6.6, an album in 3.1 for 4.5,
  the queue in 4.8 for 6.3. Not measured on a player.
- Glyphs of the status bar, the control centre and the search field are made once at
  the size they are shown in (`sx_glyph.c`), and so is the cover over an album's
  tracks; they were scaled on every frame. The queue's covers are cut by 2 px at each
  edge instead of being scaled, and are sharper.
- The ink of the status bar goes to the ten objects that wear it, not through every
  object of every page, as the player opens and closes and at each change of page.
- The library: what every row asks is prepared once, the favourites are looked up in
  memory, a windowful of rows is one transaction, and the first track of an album is
  found without a sort. The interface asks the card's database half as many file
  calls (`tests/library_rows_test.c`).
- LVGL: a line without right-to-left letters and a text without Arabic skip the passes
  meant for them (`tools/lvgl_draw_patch.py`, `tests/lvgl_text_shortcuts_test.py`).
- What is left of a frame of a list is the drawing itself.

## The fade under the header (after 1.5.4)

- The code of it has a file of its own, `src/gui/shell/sx_fade.c`, and looks as it
  did: 84 pictures of the pages, both heights and both themes, are the same to the
  pixel (`SONIX_UI_TEST_FADE=pictures`).
- It follows the list by its events instead of a timer that ran all the time, on
  pages without a list too. The band no longer stays over a page whose list is
  hidden, a list put in the place of another gets its own, and of two pages that
  slide side by side each keeps its own strength (`SONIX_UI_TEST_FADE=1`).

## Lists of the services (after 1.5.4)

- The scrollbar of a list stands in the margin beside the rows, as in the library: in
  the services, the radio and the common search it lay over the tracks' times.

## Two looks for the tiles and for the player's page (1.5, for trial)

- Appearance has two choices of its own. "Tile look": *Minimal* puts a large glyph
  in the middle with the name under it; *Extended* is an even grid of plates with
  the name and a line about the section. "Player look": *Minimal* is the page as it
  was, without the collapse button, the queue chip and the status bar; *Extended*
  shows the whole sleeve with rounded corners under the status bar, shuffle and
  repeat on either side of the transport, and a line at the foot with what plays
  next, which opens the queue. Tiles start Extended, the player starts Minimal.
  Both change at once, without a restart, with a track playing or not.
- Networks is always the even grid: every tile says whether its service is on.
- A message at the foot of the screen is one line of 48 px (it was 88), in the
  colours of the theme, and stands clear of the mini player and of the player's
  panel.
- Settings that have no say in the Extended player are left out of the lists
  while it is on: the blurred sleeve under the controls, the two "hide" switches
  and the status bar switch.
- The format of the file is no longer cut off at its foot after a change of track,
  the words of a song without artwork stand on the blurred background alone, and a
  station offers no shuffle, no repeat and no "Chapters".
- Checked on the PC build only: `SONIX_UI_TEST_LOOKS` (`1`, `player`) in
  `make test-ui`, and the older scenarios run in both looks. Not yet run on a
  player.

## Every text size, on every page (1.5)

- A name, a value, a tab, a heading or a button that does not fit its place at one
  of the larger text sizes steps down a size or takes a second line, and its card
  grows with it. Words are no longer broken in the middle, nor lines cut at the foot.
- A change of language fits the pages that are already built to the new words, as a
  change of the text size does.
- The Spotify page's button answers in a line when there is no sign-in file on the
  card, instead of repeating the whole instruction.
- The names under the shade's buttons are one size on the whole card, on one line
  or two, and none is cut or left short after the size is changed back. The card
  draws its rows closer when the text grows, so that all of them fit the screen
  (`SONIX_UI_TEST_SHADE`). The largest size is no longer marked as experimental.
- What the listener's own names and tags are too long for still ends in dots.
- Checked on the PC build only: all settings pages and 84 screens at the three
  sizes and both heights, in twelve languages (`SONIX_UI_TEST_SETTINGS`,
  `SONIX_UI_TEST_TEXT`, `SONIX_UI_TEST_LOOKS=text`). Not yet run on a player.

## Streaming pages in line with the rest, and their covers (1.5)

- A track of Yandex Music or Zvuk no longer wears the sleeve of its neighbour. When
  the next track was still on its way the page had its title already and the file of
  the one before; it asked for the cover of that file. It now waits for the track,
  with the plate of a track without artwork in the meantime.
- A cover that did not come with its track is asked for again while the track plays
  or is the next one: at once, then after 5, 20 and 60 seconds. It used to be asked
  for once, and the track stayed without a picture for as long as it was in the cache.
- Every search is the same field, with the magnifier, the cross and the search key,
  and the same row of filters, which slides sideways when a language makes it longer
  than the screen. Tidal, Qobuz, Subsonic and podcasts have the choice of where to
  search in the heading, as the others do; Yandex Music has the magnifier in its
  heading instead of a card.
- Lists of Tidal, Qobuz and Subsonic have the queue in the corner, their first pages
  are one group of rows, an empty list says so in the middle of the page, and the
  buttons over a list start at its edge.
- Yandex Music and Zvuk ask before signing out, as the others do.
- Filters and buttons between a heading and a list stay visible when the list is
  scrolled: the band under the heading used to paint them over, in the library too.
- Checked on the PC build only: `SONIX_UI_TEST_YANDEX_COVERS` and
  `SONIX_UI_TEST_SERVICES` against stand-ins of the services, and
  `tests/stream_cover_test.c`. Not yet run on a player or against the real services.

## Launcher and settings, gone through page by page (1.5)

- The launcher holds up to eighteen tiles (twenty-four since 1.6.1). One taken off stays off after a
  restart, tools can be put back, the minus can be undone, a tile can be carried
  between pages, and an empty launcher offers a tile or the original layout.
- "Remove from home" in the settings' list takes off the tile it was asked
  about. An undone removal turns the launcher to the tile, a reset leaves nothing
  to undo, and a full launcher stays in the rearranging mode when it says so.
- With a Cyrillic layout in use, the keyboard keeps a Latin one beside it, so
  passwords and addresses can always be typed.
- A graphic equaliser band moves only by its knob and shows its value. A profile
  for each output is offered on the EQ, PEQ and MSEB pages alike.
- A preset saved under a name that exists asks before it replaces it.
- A slider's drag writes the settings once, when the finger lifts.
- AirPlay, DLNA and SonixLink ride out a short loss of Wi-Fi. DLNA does not
  switch on without a card, where the incoming track is kept.
- The day roller follows the month and the year; years end at 2037, the last one
  the player's clock can hold whole.
- Remapped buttons go back to the original with one action; the developer
  options can be hidden again.
- A long message is shown to its last word and stays up long enough to be read;
  past two lines it used to lose its end.
- Sizes, rates and decimal marks are written the way of the chosen language. No
  settings title is cut short in any of the twelve languages at either height.
- Checked on the PC build only: `SONIX_UI_TEST_HOME` and `SONIX_UI_TEST_SETTINGS`
  in `make test-ui`, and the unit tests beside them. Not yet run on a player.

## Bounded work and persistence (1.4.2 performance refinement)

- The GUI bridge yields after eight callbacks or four milliseconds, preserving
  pending work without starving input. File and playlist completions retain an
  owner until the GUI consumes them, even when its ordinary callback queue is full.
- A failed file-worker start reports an error without running disk work or
  changing the UI thread's scheduling priority. File mutations retain the exact
  mounted-card identity and directory descriptors through completion and cleanup.
- History and frequent playback-position checkpoints use bounded, sleeping
  workers. Closing the library ends imports before draining accepted history;
  position-only updates after reopen verify the current queue entry in SQLite.
  Full queue/configuration writes are not all asynchronous yet.
- Player motion reuses existing artwork surfaces and avoids repeated grayscale
  conversions and unchanged background invalidations. Cover work applies the
  current requested priority after waking, rather than a stale pre-wait priority.
- External PCM recovery has a bounded no-progress window and one same-format
  reopen, retaining live conversion buffers and allowing stop requests to finish.
- Sanitized tests, negative controls, full LVGL flows at both panel heights and
  real R1 checks cover these changes. Short matched CPU samples show no material
  screen-off increase; they do not establish longer battery life or eliminate
  the separate rare reboot/Bluetooth investigations.

## History handoff and stable player geometry (1.4.2)

- Starting music or a podcast from History refreshes the full player's title,
  artwork and transport, just like the ordinary catalog routes. Resuming the
  already-loaded item keeps the existing pause/resume path; books retain their
  saved checkpoint.
- The signal-chain line keeps its existing height while details are enabled,
  even before the decoder reports the source format. Seek and time controls no
  longer move when that text arrives. No new timer or background work is added.
- Mixed book/music History and unknown-to-known format layout checks pass in
  the real LVGL application at both panel heights. The exact R1 runtime also
  switched book to music with correct artwork/transport, then resumed the book.

## Direct player gestures (1.4.2)

- Pulling the mini-player upward reveals the existing player under the finger;
  a short cancelled pull returns to the mini-player. Seek-on-hold stays separate.
- The same 72 px edge Back used by catalogs dismisses the player without
  changing tracks. Central artwork swipes move the sleeve, then commit once on
  release; books retain chapter navigation and podcasts their time skips.
- Album-cover browsing has an explicit Music menu action. The hidden upward
  gesture on Music tiles is removed, leaving tile scrolling and mini-player
  opening distinct. No new permanent timers, per-frame image decoding or effects.
- R1 checks include a held opening pull, cancellation, edge Back to the opener,
  artwork drag with actual queue advancement, and explicit cover-browser entry.
  Installed program, settings and databases were restored after testing.
- Short matched screen-off FLAC checks used about 5.5% CPU in both baseline and
  candidate; paused load stayed near 1.1%, with stable memory. This USB-connected
  CPU/RSS comparison is not a battery-discharge or autonomy measurement.

## Navigation, queue and book continuation (1.4.2 UX refinement)

- Edge Back owns the leftmost 72 px; row actions start between 72 px screen
  margins, so the two regions never overlap. A stationary row hold is not armed
  inside the Back strip; taps and vertical scrolling remain available. Movement
  cancels a row hold. A deliberate edge pull and dwell goes Home on release;
  pulling back cancels it. Holding the visible Back button also goes Home.
- Opening the playback source restores catalog parents instead of returning
  Back to the full player. The Music caption explicitly names its destination.
- Shuffle and repeat are two choices in one sheet: a switch, and none / list /
  track / through folders. The queue and player counter show actual playback
  order. Indexed Play Next marks survive mode changes, Undo, index refresh and a
  restart; stale row/menu actions are rejected.
- Continue resumes an unfinished book immediately. Finished, empty or missing
  selections open the book library. Zvuk's home reserves separate queue/search slots.
- Exact target runtime checked on R1: 698-track queue, real Next, natural
  repeat-list wrap, book continuation/ending, catalog parents, gestures and
  screen off/wake. Installed program, settings and progress were restored.
  ASan/UBSan queue tests and five full LVGL flows passed on both panel heights.
  Signed-in Zvuk header/search used the host fixture; native checked signed-out
  header/chapters. Bluetooth acoustics, deep suspend and R3 hardware were not
  repeated in this UI wave. Final image extraction and legacy OTA fixtures passed.
  The final 72 px edge also passed all five host flows on both panel heights and
  the exact candidate runtime on R1: slow/diagonal edge Back, 71/72 px ownership,
  vertical scrolling and movement/hold separation. The installed program and
  settings were restored; the new whole image still needs a manual installation.

## Touch delivery and resume responsiveness (1.4.2; R1 runtime verified)

- Queued touchscreen press/release frames are delivered separately instead of
  losing a short tap while the GUI is busy. Pointer polling and idle timers
  stay unchanged. The build applies the idempotent LVGL evdev patch from
  `sonix-player/tools/lvgl_evdev_frames.py` before dependency timestamps are read.
- WAV and decoded resume share one PCM reopen path. Driver close, settling,
  routing and open run on the playback thread without holding the UI state
  mutex. Newer playback commands and output changes invalidate a late result;
  the same owner closes it, preserving the requested track and position.
- Component checks cover actual evdev frames, real LVGL dispatch with the
  production tap guard, slow/failing PCM opens and command races. The final
  ordinary LTO/O3/fresh-PGO program passed 20 ms taps without duplicate toggles,
  cover-drag cancellation, WAV/decoded resume, seek, books and screen-off/wake
  on R1. Hardware getter latency percentiles have not been measured.

## Download queue safety (1.4.2)

- A failed, empty or cancelled Yandex album expansion adds no tracks and cannot
  turn a negative API result into an offset before the pending queue. The
  existing error event, following jobs and successful track order are retained.
- The extracted production branch passes ten ASan/UBSan host cases and the same
  ten standalone MIPS cases on R1. This is component verification; a real
  simultaneous Yandex/Zvuk account-download run remains untested. The final
  release image includes this fix; installed-image boot is checked separately.
- Concurrent Yandex/Zvuk saves yield to playback cache traffic rather than to
  each other's background jobs. The existing all-download flags still protect
  storage handoff and network power; providers without the optional playback
  hook retain their previous priority. Concurrent host and standalone MIPS
  checks cover priority, cancellation, resumption and the fallback contract.

## Bluetooth output recovery (1.4.2; R1 runtime verified)

Scope, measurements and remaining limitations: `docs/history/releases/RELEASE_1.4.2.md`.

- Only the standard Graphite 2 player is available. Legacy Waveform/Studio
  preferences open the standard player; the layout selector is removed.
  The retired layouts, their hidden widgets and waveform canvas/worker are
  removed. Other playback, lyrics, accent and artwork settings are retained.

- LDAC handle allocation/free is bound to the matching encoder or decoder
  library. This removes retained encoder buffers caused by the stock libraries'
  colliding API names while keeping LDAC input, output and adaptive ABR.
  Native standalone encode/decode, repeated PCM tests and the ordinary R1 USE
  runtime cover the fix. See `docs/guides/BLUEALSA_BUILD.md`.

- Signal-chain telemetry reports source bitrate, measured LDAC ABR
  bitrate and a differing negotiated wired/USB PCM format. It reuses the current
  player line and disclosure, bounded signal caches and the existing ALSA open;
  no new poller, timer or SD telemetry writes. Contracts and limitations are in
  `docs/guides/BLUETOOTH_TELEMETRY.md`.

- A failed audio output pauses the existing source at its current position
  instead of replaying the file from its beginning. Resume retries only the PCM;
  another failed reopen keeps the source paused. Newer play/stop/seek commands
  take precedence over an old write error.
- Bluetooth route changes restore playback position and pause state atomically,
  using the existing play-at/paused-at commands. A zero-position start clears
  any seek left over from the preceding request.
- If the output fails before a decoder can enter its pause loop, Resume rebuilds
  that context at the retained position. Explicit stop/card handoff cancels this
  cold retry; there is no background reopen loop. LDAC defaults to adaptive ABR
  unless a user has explicitly saved another quality mode.
- R1 packages require the rebuilt BlueZ 5.54 daemon described in `BLUEZ_BUILD.md`:
  callback reference and delayed reconfiguration lifetime fixes, missing-endpoint
  guards, original plugins/pairing storage and HiBy ACL priority support.
  ALSA/BlueALSA versions, codec libraries, ALSA plugins and controller firmware
  are preserved; the two service executables are rebuilt with scoped fixes.
- Source-level sanitizer tests and the final ordinary LTO/O3/PGO R1 runtime
  cover retained position, reconnect, telemetry, books and screen-off/wake.
  Codec refusals preserved the source and daemon liveness. This does not claim
  that all Bluetooth negotiation failures, RF stutters or rare device reboots
  are fixed. Installed-image boot acceptance remains separate.

## Listening context and mini-player (1.4.1; R1 runtime verified)

Release image, hardware coverage and remaining limitations: `docs/history/releases/RELEASE_1.4.1.md`.

- Normal mini-player uses an 88 px cover, a readable two-line caption and a
  full-colour action button. Compact keeps its smaller footer without artwork;
  Home uses Normal while the saved Compact preference applies elsewhere.
  Artwork reuses the existing cache, with a small-thumbnail fallback.
- Holding the mini-player previews a relative seek with target time and delta;
  releasing commits once. Moving upward, losing the press or changing tracks
  cancels. Unknown-length/live playback retains its ordinary controls.
- Listening history records confirmed audio starts, including local books and
  podcasts. Pause/resume and updated tags keep one event; a new listen gets a new
  event. Pending writes are bounded and tied to the card that admitted them.
  History and queue captions identify the source before the artist.
  Untagged files fall back to their filename; old empty history titles display
  the fallback without rewriting stored records.
  When upgrading from the old Recently Played view, an empty history imports its
  last 100 indexed entries once. Existing full history and play counts are kept;
  interrupted imports retry atomically without duplicating or repopulating a
  cleared history.
- Card and service playback origins are remembered independently of browsing.
  Section tiles reopen the last catalog page and scroll position in the current
  session; a player-menu action opens the confirmed playback source. A first
  entry without browsing context falls back to that source. Contexts are
  invalidated on a card change; catalog pages retain their existing data.
  The Music tile labels its remembered destination as "Return to: ...", so a
  book playing from Audiobooks is not mistaken for the last music folder.
  Returning to a source reuses existing catalog pages and queue state; it does
  not start a replacement wave. Queue shortcuts open the existing queue or book
  chapters, and Back retains the caller's navigation context.
- Everywhere search shares one query with Card, Yandex Music, Zvuk, Tidal,
  Qobuz, Subsonic/Navidrome and the podcast directory. Connected sources appear
  in the source picker; their native clients and pages handle result actions.
  Podcast feeds retain their own type rather than becoming music albums. A small
  grouped overview links to each full result list. Network search runs only on
  submission, uses bounded payloads and exits each service worker when idle.
  Slow services do not delay each other; pending work coalesces to the latest
  query. Type filters appear after submission and filter retained results
  without network requests. Editing shows deduplicated query history. Late query,
  card and logged-out-service results cannot replace current results. A retry
  addresses only its source, retaining other results. Overview workers also cap
  response bodies at 256 KiB each, without limiting native lists or downloads.
- Close-delimited API responses reject a network read failure instead of
  reporting a partial body as successful. A clean EOF and an intentionally
  limited prefix retain their existing behavior.
- Rounded menus, the quick panel and mini-player share palette-specific edge
  rendering. Graphite uses quiet curved edges; LCD keeps its mini-player plain
  while separating overlay menus and the quick panel from nearby cards.
  Terminal palettes retain full frames. These edges do not change control sizes
  or add background work.
  Dynamic list headings stay in the header row even when created before their
  title is available.

## Bluetooth service lifecycle (main; replacement image pending)

- A BlueZ or BlueALSA owner replacement invalidates cached endpoints and late
  replies. The existing worker reopens the bus; recovery cannot be lost when
  its ordinary command queue is full. Startup waits can reopen too, retaining
  the original loss reason across reader retirement.
- Ordinary BlueALSA codec restarts retain the existing handoff grace and
  reconcile fresh device state. No new worker, polling timer or dependency is
  added. A real R1 ordinary LTO/OFF run exercised LDAC330/990, OFF/ON, pause,
  seek, track changes and screen-off playback at44.1kHz/S32.
- This fixes client lifecycle handling, not the stock Bluetooth daemon crash
  or RF stutter. The prepared PGO image documented in `docs/history/releases/RELEASE_1.4.0.md`
  predates this change; replacement profiling and final-image checks remain.

## Release polish and responsiveness (1.4.0 prepared)

- The training-only profile capture shares GCC 9's serialized flush entry with
  fork/exec, preventing concurrent access to GCOV's shared output state.
  Normal player builds contain no capture thread or profiling counters.

- Appearance offers Normal (default) and Compact mini-player modes. Compact
  uses a 56 px card in a 72 px reserved footer with a 64 px pause target;
  track and artist share one ellipsized line. Existing gestures and numerical
  thresholds are unchanged. Idle/resume cards retain their normal geometry.

- Live radio keeps full and mini-player text in step as connection status
  and on-air metadata change. Revision snapshots preserve pending updates,
  including stations without ICY titles, errors and reconnection.

- Ordinary PCM opens that began on Bluetooth recheck route identity and activity
  during a finite retry budget. A stale fallback cannot clear a newer route;
  diagnostics identify the actual fallback output and elapsed retry time.
  Codec handoff grace is preserved. USB/DoP, command cancellation and PCM
  resume ownership are unchanged. Ordinary OFF route tests passed; fresh final
  Bluetooth acceptance remains untested because the headset was unavailable.

- Global search keeps its last selected source when going Back and reopening.
  Switching between input pages preserves the original opener and each source's
  own query; it does not add the previous source to navigation history.
- Firmware updates come from a file on the microSD card, which the player can
  fetch itself from the GitHub releases of the repository named by `ota-repo` in
  `system-info.json`: only when asked to, test builds only when the listener has
  turned them on, never without a SHA-256 that matches. Without `ota-repo` there
  is only the card. See `RELEASING.md`.
- Palette-aware keyboard backgrounds keep the LCD and terminal families coherent.
  Caret colours follow theme changes beyond the first twelve fields; unchanged
  key captions no longer reset their text buffers during recolouring.
- Terminal palettes have subtle card frames; the mini-player progress stays
  inside its rounded corners. Settings titles reserve room for their values.
  Flat album backgrounds no longer allocate a dithered gradient strip.
- Wi-Fi retains pending power/scan intent when its command queue is full and
  preserves accepted connection ordering. Late association updates the current
  network card in place; signal-only updates keep the list and its scroll.
- Bluetooth metadata updates when a lazy track gains proper tags or duration
  without changing its filename; unchanged snapshots are not republished.
- Paused playback waits on its existing eventfd instead of polling after the
  local PCM closes. Release deadlines and resume settling remain unchanged;
  Resume, Seek and output handoff wake the same playback owner.
- The optional performance-report signal is harmless when statistics are off;
  it does not enable counters or add a background timer.
- Shared card and Wi-Fi status setters skip identical text and subtitle roles,
  avoiding redundant text allocation and layout invalidation. Live text, palette
  styles and ellipsis expansion keep their existing behavior.
- Home/More network subtitles follow delayed radio connection changes through
  the existing radio poll. Bluetooth searching rows follow the state actually
  drawn, including refusal before the first poll. Queue source notes follow late
  titles while preserving a gesture already under the pointer.
- Bluetooth commits power, scan and operation state only with queue admission.
  A full queue retains the latest volume intent; OFF or a changed sink clears it.
- Bluetooth discovers BlueALSA PCM streams that already exist when the player
  starts, using the daemon's actual ObjectManager path. It no longer needs a
  later reconnect signal to discover an already available headphone output.
- AutoEQ binds index, profile-cache and preset writes to the card that admitted
  the request. It releases card descriptors during HTTP and validates the preset
  before publishing and applying it; failed required saves retain the active sound.
- AutoEQ search opens offline and uses an existing index on a read-only card.
  Cached profile hits avoid network and cache rewrites; cold transfers fail early
  when the required card write is impossible. Index staging uses bounded internal
  disk storage, without a RAM fallback or a new background polling timer.
- EQ, PEQ and MSEB rebuild from a coherent settings snapshot, preventing a GUI
  edit during rebuild from leaving old coefficients marked as current. Audio
  retains its previous complete snapshot when publication is busy; it does not
  wait for GUI or file IO. Filter math and preset formats remain unchanged.
  See `EQ_SETTINGS_2026-10-22.md` for verification and measured overhead.

## Palette controls, search and playlist safety (alpha25)

- Eight optional palettes extend the existing Graphite 2 appearance. The legacy
  palette remains the default; existing geometry, fonts, icons and controls stay.
  Panel backlight, fixed/cover accent and cover-tinted surfaces remain independent.
- Monochrome artwork and forced-color content placeholders are separate controls.
  Visible artwork uses lazy shared grayscale copies, capped at 3 MiB; hidden
  copies are released. Switching these options refreshes cached playlist rows.
- Global search offers an explicit source and remembers the last chosen source
  in memory. Cancelling its picker preserves the current query; choosing another
  source opens that service's own search rather than copying the query.
- Saving a queue uses bounded worker batches, supports 20,000 entries and rejects
  oversized inputs before publishing a partial result. Import replacement keeps
  the old playlist on failure; valid empty migrated playlists remain visible.
- Playlist create, rename, append, reorder and removal reject a foreign database
  transaction and check their own commit. Failed operations preserve the previous
  content and metadata instead of acknowledging partial success.
- The playlist import action stays above the mini-player. Hidden playlist-name
  fields stop their cursor animation and restore it when reopened; other keyboard
  owners keep their current behavior.
- Returning through older playlist history restores ordinary browsing after a
  picker visit, without cancelling an already captured queue export. Search hints
  in seven streaming pages follow the new palette colors; legacy rendering stays.
- Independent fault/sanitizer checks and all ten combined host UI scenarios passed
  at 480x800 and 480x720. The final source passed target LTO/ABI checks, fresh PGO
  training and an exact profile-use R1 run. The image was packed and verified;
  its first post-flash boot remains separate. See `ALPHA25_RELEASE.md` for scope.
  No comparative battery-life or speed improvement is claimed.

## Podcast pair recovery and queue refresh (unreleased)

- Podcast replacement preserves the old audio and metadata together when saving
  fails or is cancelled. A bounded recovery record lets the existing worker check
  interrupted saves; conflicts preserve files instead of guessing what to delete.
- Unverified files are not offered as completed downloads. Ordinary manual audio
  and unrelated files remain available without background recovery scans.
- Next, Previous and automatic queue boundary checks refresh a changed library
  source before choosing a track; explicit queues and shuffle behavior are retained.
- These changes passed independent fault/sanitizer tests. Six isolated R1 RAM/FAT
  filesystem runs passed; live interrupted-download recovery remains a separate
  acceptance check.
- See `PODCAST_PAIR_RECOVERY_2026-10-22.md`. The separate unexpected reboot
  investigation remains open; these checks do not establish its cause.

## Home and catalog navigation after alpha24

- Swipe a Home shortcut left to remove it, with Undo that preserves later edits;
  existing card geometry and reorder grips remain intact.
- Continue Book taps resume directly; hold shows the saved/live chapter and time.
  With no selected book, a finished book or a missing checkpoint/file, tapping
  opens the existing book library to choose the next listen.
- Back in Yandex and Zvuk restores the previous list position with one final bind;
  stale responses do not disturb a newer request.
- See `UI_NAVIGATION_2026-10-21.md` for contracts and verification scope.

## Podcast storage isolation after alpha23

- A previous-card podcast download cannot create, replace or clean files on a new
  card at the same mount point; file mutations use short admitted directory handles.
- Network waits hold no card descriptors. Detach cancels without blocking storage
  shutdown; unique staging files are checked before append, publish and cleanup.
- Runtime remount recovery invalidates old epochs even after a missed removal
  event; healthy duplicate insertion events preserve playback. Hotplug reads keep
  space for the string terminator.
- Independent barrier/fault tests and native R1 filesystem fixtures cover stale-card
  isolation, cancellation and write errors. Those isolated checks used no new PGO;
  alpha25 later trains and checks the combined final source.
- See `PODCAST_STORAGE_SAFETY_2026-10-21.md` for verification scope and the separate
  audio/sidecar publication issue #30, addressed by the pair recovery above.

## Point fixes after alpha22

- Podcast paths use caller-owned copies and reject truncation; formats and epoch checks remain compatible.
- Toast touches belong to one notification; replacement cannot dismiss or undo the next one.
- Independent sanitizer/pointer regressions, integration host, target LTO/ABI and bounded R1 app checks passed; full-image acceptance remains separate.
- See `POINT_FIXES_2026-10-21.md` for verification scope and the separate outstanding downloader storage defect.

## Alpha22 reliability candidate

- Card-import generations and source-file checks revoke late SD mutations.
- HTTP rejects incomplete/malformed chunked bodies while retaining bounded prefixes.
- Podcast checkpoints drain in-flight writes and reject previous-card jobs.
- Config reads use caller-owned snapshots; revision-aware saves check durable replacement.
- Graphic-EQ drags update audio immediately and save on release instead of each step.
- Qobuz/Tidal/Subsonic publish growing-file bytes only after successful flush.
- See `RELIABILITY_FIXES_2026-10-21.md` for contracts and verification limits.

## Playback feedback candidate after alpha21

- Play/pause taps stay within visible artwork; seek misses preserve playback.
- Book artwork swipes select chapters/parts; the queue action opens chapters.
  Shared rows show the current chapter and persistent natural-completion
  marks. Seeks never infer earlier completion. The existing position worker
  handles bounded, card-scoped history writes; no new timer/thread is added.
- Repeated Previous has an eight-second restart window for headset holds.
- M3U import accepts 20,000 entries with incremental allocation and rejects
  oversized/failed reads before replacement. Yandex compact lists and bounded
  page caches are tested beyond 5,000; construction failures are reported.
- See `PLAYBACK_FEEDBACK_2026-10-21.md` for tests and remaining limits.

## Spotify integration candidate

- The alpha21 R1 image omits the Spotify transport to stay within its fixed
  rootfs partition. Integration sources remain available; an absent transport
  hides Spotify from the service picker. Other services, fonts and languages
  remain included.

- Graphite 2 service pages reuse the existing lists, navigation, queue,
  mini-player, track actions and global sleep timer. Premium is required;
  offline downloading is not implemented.
- An on-demand MIPS librespot process provides catalog/stream transport.
  Sonix owns Vorbis decoding, output, DSP and ReplayGain through its existing
  audio path. Stream metadata arrives before playback; cached file names
  are not substituted for service titles.
- Cache trimming preserves the playing and prefetched tracks without reading
  the GUI-owned queue from a background thread. Read-only Spotify items never
  become local library favourites through their cache paths.
- Host and native fixture tests cover navigation/scroll state, queue changes,
  cancellation, service switching and sleep. Real Premium authentication,
  playback, long-running stability and battery life remain unverified.

## HiBy 2.0 and dependency candidate

- The R1 BCM candidate keeps the official 2.0 power, shared SDIO power and
  fuel-gauge modules/loaders with a matching Sonix-patched kernel. Its first
  boot and deep suspend remain separate hardware acceptance checks.
- SQLite 3.54.1, private OpenSSL 3.5.9, ALSA 1.2.16.1 and matched BlueALSA 5
  components have passed isolated R1 userspace checks. ALSA keeps the stock
  unversioned client ABI; the original system OpenSSL 1.1 remains available.
- LTO remains enabled. This intermediate image deliberately disables PGO;
  training follows acceptance of the new base. No battery-life or overall
  speed improvement is claimed. See `STOCK2_MIGRATION.md` for limits.

## Native streaming application parameters

- Alpha21 packaging is prepared to use the Tidal and Qobuz application
  parameters from the user's stock R1 image through the existing sealed-key
  loader. Key values and account sessions stay outside Git.
- Tidal accepted device authorization and returned `authorization_pending`
  when the native client pair was supplied. Qobuz returned its public album
  catalog. Personal login and signed audio playback remain separate checks;
  see `docs/guides/NATIVE_STREAMING_KEYS.md` for the evidence and limits.
- The same private resource includes the owner's Podcast Index and Last.fm
  application parameters. Podcast Index accepted a signed catalog request.
  Last.fm returned HTTP 403/error 11; login and scrobbling remain unverified.

## Browse streaming catalogs without search

- Yandex Music and Zvuk expose Discover and Audiobooks directly on their
  service pages. Existing search, collection, queue and saved-media entries remain.
- Yandex lists current service playlists and the audiobook chart, editorial
  sections, new arrivals and genre categories supplied by its catalog.
  External promotions and unsupported entity types are excluded.
- Zvuk exposes recommended playlists and separate general/children's book
  recommendations. Books load 20 at a time with explicit More books navigation;
  Back returns through the existing list history. These are recommendation lists,
  not a replacement genre taxonomy or a claim to enumerate the whole service.
- Selecting a book opens the existing typed book page and its download action.
  Browsing does not autoplay or download audio. Only visible cover rows use the
  existing bounded thumbnail worker; no catalog polling or persistent catalog
  cache is added. Existing authentication and playback-quality code is retained.

## Graphite 2 personalized Home

- Five configurable shortcuts and a permanent More tile in the last grid cell.
  Rearrange through Appearance > Home screen or hold a Home tile. Choose whole
  sections, music-library views, Files, search, or an available streaming service.
- Removed top-level sections stay in More. Removing a nested shortcut leaves its
  original library/service entry intact. Accounts, downloads and queues are retained.
- The categorized shortcut picker uses the existing Graphite sheets; no extra
  Home widgets, cover downloads, polling timers or network fan-out are added.
- Home captions use cached library counts and connection state. A stable subtitle
  slot is retained on every tile.
- Continue Book remembers the last book actually played and resumes the existing
  saved position. Playing/paused books retain their live position; finished or
  unavailable books never silently restart or switch identity. Hiding the tile
  does not forget the book.
- A finished book or empty Home selection opens the book library instead of
  replaying the old book. An unavailable checkpoint explains the problem and
  opens the same library; choosing a book remains an explicit action. The hold
  sheet still offers details and other book actions.
- Files hides FAT recovery directories (`FOUND.000` through `FOUND.999` and
  `LOST.DIR`) by default. Show service files restores access without deletion;
  ordinary folders such as `Found.music` remain visible. The music folder
  browser and recursive music queues use the same recovery-name filter.
- A permanent Settings button sits beside brightness in the quick panel. Search
  is available through More or an optional Home shortcut; choose local music,
  Yandex Music or Zvuk before opening that source's existing search. No query is
  sent until submitted. Local audiobook search is not added by this change.

## Quick actions and shared sleep

- Optional My Wave and Liked tracks shortcuts open Yandex Music directly, with
  the service named below the tile. Holding the Yandex tile offers these two
  actions before layout controls. Existing Home layouts are not changed.
- Reopening an active wave reuses its queue; a paused wave resumes. Replacing
  other playback requires confirmation. Liked tracks open for browsing.
- One sleep countdown follows playback across local music, services, books,
  podcasts and radio. Pause and source changes retain the deadline; expiry is
  one-shot. The quick panel opens the same picker as the full player and shows
  remaining time. Track, chapter and album boundaries remain available where
  supported; custom durations remain in the existing playback settings.
- Legacy sleep controls collapse to one without duplicating panel buttons.
  Existing duration profiles are read without boot-time writes; the first armed
  profile in music/book/podcast order supplies the initial common setting.
- Files hides dot entries and known desktop service entries by default. Its
  header menu can show them, including in destination selection. Recursive
  file operations still include hidden children; no files are deleted or moved
  by this visibility preference.

## R1 USB storage handoff

- Kernel USB events wake the existing watcher so brief enumeration windows are
  not missed. The current controller, host and card ownership are checked again
  before export; an event alone never authorizes access to the card.
- A stalled connection gets one guarded restart of the empty USB reader. Card
  services and ordinary unmount checks remain mandatory; no forced or lazy
  unmount is used.
- Spawned helpers do not inherit open music files or sockets across exec.
  Bluetooth services can therefore outlive the player without retaining an old
  track and indefinitely blocking card release.

## Sonix 1.3 adaptations for Graphite 2

- Persistent listening history in the queue menu, including stored names for
  lazy streaming entries and a bounded row pool.
- Queue selection/removal with Undo and grip-based reordering of upcoming
  tracks. The current track stays fixed. The add policy can ask each time,
  play next or append; explicit swipe actions retain their meanings.
- Direct RSS podcast feeds and OPML fallback with listening state retained;
  native and Ogg FLAC internet radio.
- LRCLIB lookup and explicit local `.lrc` saving; JPEG/PNG/GIF viewing in Files.
  Searches and image decoding run outside the GUI thread.
- Numeric PEQ Gain/Q entry using Graphite controls. (The metronome under More is a
  plugin now.)
- Automatic network time with optional HTTPS zone discovery (off by default),
  Czech keyboard/translation, and 1% quick-panel brightness minimum.
- R1 recovery preparation wizard with verified backups and separate repair
  confirmation. Startup never automatically patches recovery.

The existing R1 audio-driver pair is retained: upstream's new PCM stop fade
does not distinguish DoP payload. S24 support is preserved. Charge-only startup,
RTC wake and gauge changes require model-specific hardware acceptance; host
fixtures alone do not establish charging or analog-output correctness.

---

## Supported audio formats



`.wav` `.flac` `.mp3` `.ogg` `.opus` `.m4a` `.m4b` `.mp4` `.aac` `.wv` `.wvc` `.ape` `.dsf` `.dff` `.aif` `.aiff` `.aifc` `.caf`

**CUE sheets** split a single ripped disc into up to 99 tracks, taking the format from the file the sheet points at. WAVs carrying their own RIFF markers work the same way.

**WAV and AIFF tags** are read from the ID3 chunk taggers add to them, so titles in any script and the cover come through; a WAV's own INFO list fills in whatever that leaves empty.

**Metadata compatibility** includes chained, compressed and data-length-indicator
ID3 frames, UTF-8 text from older taggers, APEv2 tags on MP3, AIFF NAME/AUTH and
CAF info. Native FLAC skips cover blocks while scanning, retains STREAMINFO and
uses leading ID3/trailing ID3v1 only to fill missing fields. Opus R128 and explicit
ReplayGain keep their priority. For supported named formats, the file signature
can correct a misleading extension; ALAC inside MP4 keeps its original bit depth.
A CUE referencing a converted WAV can find a neighboring FLAC, WavPack or APE.

## Audio

- **Volume** - The same volume curve as the stock player is used.
- **Remember Volume** Four levels remembered separately, one per output: 3.5 mm, 4.4 mm, USB-C, Bluetooth,
  and over Bluetooth one per pair of headphones.
- **Graphic EQ** - 10 bands at 31 Hz to 16 kHz, ±12 dB. Ten built-in presets and
  as many of your own as you like.
- **Parametric EQ** - 10 bands, each with frequency 20 Hz to 20 kHz, gain
  ±15 dB in tenths, Q from 0.10 to 10.00, and five shapes: peak, low shelf,
  high shelf, low-pass, high-pass. Preamp −15 to +6 dB. The page draws the real
  response, computed from the coefficients that are running. Presets are
  Equalizer APO files in the `PEQ` folder of the card: the `ParametricEQ.txt`
  that AutoEq publishes for your headphones loads as it is, and a preset saved
  on the player opens in APO.
- **MSEB** - HiBy's MageSound tuning, matched to the stock player: 10
  characteristics driven by 13 filters, with the slider travel selectable
  between 20, 40 and 100.
- **Soundfield** - mid/side width from mono to twice natural.
- **Channel balance** - ±20 dB in half-decibel steps.
- **Crossfeed** - level, cutoff and delay, all adjustable.
- **ReplayGain** - off, track or album, read from the tags.
- **Fade** - one to twelve seconds at the track boundary.
- **Gapless** - the PCM device stays open between tracks of the same shape.
- **DSD** - DoP by default, with nothing in the chain allowed to touch the
  samples; or converted here to 176.4 kHz PCM. DoP falls back to conversion by
  itself when the device refuses the rate.
- **DAC controls** - four digital filters, DRE, NOS, high gain, and DSD gain
  compensation from 0 to 6 dB.
- **Line out** - drives the jack at a fixed level for an amplifier, refuses
  volume changes while on, and puts your level back on the way out.
- **USB DAC** - the player becomes a USB sound card, 32 kHz to 384 kHz.
- **USB audio out** - a DAC or USB-C headphones driven with the player as host.
- **In-line remote** - the three-button cable remote: one click play/pause, two
  next, three previous.

## Library

- **Sorting across alphabets** - a collation that groups by script, folds case and accents, and skips leading articles unless you turn that off.
- **A–Z strip** - shown when scrolling a list.
- **Search** across tracks, albums and artists.
- Search results reflow around the on-screen keyboard. A compact horizontal row switches between All, Tracks, Albums and Artists, including categories with no matches. The six recent queries remember their category, can be repeated or removed individually, and ignore blank submissions and duplicate queries.
- **Albums with the same name stay apart** - an album is its name and whose it is: the album artist, the artist when there is none, and the folder when there is neither.
- **Quality badges** under a title: lossy, CD, Hi-Fi, DSD.
- **Playlists** - create, rename, reorder, delete. A long press on a row of All tracks, Albums, Artists or Album artists starts a selection, and the chosen tracks, albums or artists go into the queue, the favourites or a playlist together. Inside a playlist or the favourites the selection also takes the chosen tracks out, after asking. In the file browser the same works on tracks and folders, a folder bringing everything under it. A backup writes an extended M3U to the card that other players can read; import reads one back, resolves missing entries by file name, and reports what it found.
- **Shuffle and repeat** - chosen apart, in any pairing: shuffle on or off, and no repeat, repeat all, repeat one or on through the folders. Switched on in the middle of a list, shuffle deals everything not heard yet; tracks by one artist are kept apart; with repeat all every round is a fresh deal, known in advance, so the last track of one already shows the first of the next. The order and what has been heard come back after a restart.
- **Albums in random order** - from any list of albums (hold the shuffle button): one record at random, played in its own order, and then another.
- **Album and folder chaining** - the next album starts when one ends, or the next folder in a depth-first walk when you came in through the browser.
- **The queue survives a reboot**, with positions, and so does the volume.

## Now playing

- Inset square artwork and the flat Graphite 2 player background, with the
  existing cover tint and monochrome artwork preferences.
- **Cover Flow** - an album carousel, swiped up from the bottom of the Music page.
- **Queue**, **Details** and, while an audiobook is loaded, **Chapters**.

## Streaming

- **Offline spoken audio** - Yandex Music audiobooks and Zvuk books download
  into the configured Audiobooks folder as complete, ordered books. A book is
  published only after every chapter and its required metadata are present;
  a failed download leaves no partial book in the shelf. The local library
  keeps chapter position, bookmarks and finished state across rescans.
- **Service podcasts** - podcast shows use album-style lists with a Podcast
  badge. Episodes can be saved individually into `Podcast/`, with service IDs
  separating equal titles. Local listening progress survives repeat downloads
  and filename changes. An entire podcast archive is never downloaded by a
  show-level action; streaming progress is not yet shared with local progress.
- **Lazy queue metadata** - Yandex Music and Zvuk resolve the playing track,
  Up next and queue labels from loaded service details before the audio file
  exists. Missing current/next details are fetched in the background; late
  titles update without restarting playback or resetting mini-player progress.
- **List artwork (opt-in)** - disabled by default: Yandex Music and Zvuk keep
  colour placeholders without thumbnail requests, worker, timer or row-art pool.
  Explicit `[streaming] list_art=1` enables small covers for visible track and
  album rows only, with no disk cache or whole-library preload. Placeholders
  remain during loading/errors; numbered album tracks keep their numbers.
- **Cache artwork isolation** - shared Yandex/Zvuk caches use each track's own
  cover, rather than another track's picture. Image writes publish atomically
  after bounded validation and rechecking card ownership.
- **Tidal** - sign in with the code on screen or with the QR-Code; Low, High, CD and Hi-res quality. Search, albums, artists, playlists, favourites and the featured lists. Favourites and playlists can be managed from the player.
- **Qobuz** - sign in with the account; MP3 320, FLAC 16/44.1, 24/96 and 24/192. Search, albums, artists, playlists, favourites and the featured lists. Favourites and playlists can be managed from the player.
- **Podcasts** - the Podcast Index catalogue: search, trending, follow up to 100
shows kept on the device.
- **Radio** - the radio-browser.info directory by language, country or genre,
plus search, favourites, recently played, and **My stations** read from a
`radio.txt` you write yourself in the card root. MP3 and AAC, HTTPS with real
certificate checking, and HLS.


## Wireless

- **Bluetooth out** - the whole stack is brought up by the player rather than by
  the firmware's scripts. Pair, connect, forget; the codec list comes from what
  the connected device announces and the best is chosen at each connection.
- **AirPods** - battery per earbud and for the case, model detection, and noise
  control: off, cancellation, transparency, adaptive.
- **Bluetooth in** - a phone or laptop connects and the player becomes its
  speaker, decoding through its own DAC. The incoming codec, rate and depth are
  shown.
- **AirPlay** - the player appears as an AirPlay target.
- **DLNA** - the player appears as a renderer.
- **Wi-Fi transfer** - a browser on the same network gets the card: upload
  files and whole folders, rename, move, delete, download, show hidden files.
  Reachable at `sonix-transfer.local`.
- **SonixLink** - a control protocol for a phone: the phone fetches the index
  once and queries it locally instead of paging over the wire. Playback state,
  queue, favourites, artwork and commands.
- **USB mass storage** - connect the device to a PC or a Smartphone to manage the files on the SD Card. Export requires a confirmed ordinary unmount; a busy card stays local. Local services resume only after USB releases the card and the filesystem is mounted again. ADB keeps the card local.

## Audiobooks

> Audiobooks go in the `Audiobooks` folder, in any subfolder: `Audiobooks/Author/Series/...` is read as the author and the series when the tags do not say.

- **Library, Series, Authors and Continue** - four sections, each sorted A-Z, Z-A or by date; the library also by recently listened, a series by the number of each book in it. Continue holds the books started and not finished, last listened first; the finished ones are behind the button beside the options.
- **A book is a file or a folder** - an `.m4b`, an `.mp3`, `.opus`, `.ogg` or `.flac` with chapters, or a single audio file is a book; audio files of one folder with the same album tag are one book whose files are its chapters, `CD 1` / `Disc 2` subfolders included, so several books side by side in a folder stay apart.
- **Author and series from the tags** - album artist or artist, `SERIES` / `SERIES-PART` and the movement name and number, in MP4, ID3v2 and Vorbis tags.
- The position is remembered per book, whatever is played in between and by whatever road the book is started again: its section, Files, a queue, the history, play after a radio station. It survives a rescan, one stopped halfway included.
- **Places of long recordings** - recordings of 20 minutes or more, `.m4b` files, files tagged as audiobooks or speech and anything in a folder named Audiobooks or Books keep a place each as well, without being in the audiobook folder. Files says under each where it was left. A queue that comes to a long recording by itself plays it from the beginning and leaves its place alone. On by default, in Settings, Audiobooks. Streamed books are not covered.
- Chapters from the MP4 container, from ID3 frames, or from the `CHAPTERxxx` comments of Opus, Ogg Vorbis and FLAC.
- The two transport buttons are set independently to 10, 30 or 60 seconds.
- Speed 0.5x to 2.0x with the pitch preserved.
- Stop at the end of a chapter, and rewind a few seconds after a pause.
- **Sleep timer** - set a timer with the desired duration and the playback is paused automatically after it elapses.

## EPUB reader

> `.epub` files need to be inside the `Ebook` folder.

- Support for EPUB 2 and 3.
- Headings, emphasis, lists, quotes, rules, images, alignment and the table of
  contents.
- Text size from 14 to 50, line spacing, word spacing, margins, three reading themes (Paper,
  Sepia, Night) and three page-turn animations.
- **Bookmarks** - double-tap the top of a page; up to 64 per book.
- A **reading bar** along the bottom with chapter, page, progress, battery and
  clock, each one optional.

## Game Boy

> The `.gb` and `.gbc` ROMs need to be inside the `Games` folder, each in a separate folder: `GB` for Game Boy and `GBC` for Game Boy Color.
> The boot ROMS need to be inside the `Games/Bios` folder, dmg_boot.bin for Game Boy cgb_boot.bin for Game Boy Color. (This step is optional).

- Games show their real cartridge names, matched by CRC32 against the libretro
  databases.
- Save states, battery RAM, five palettes, shaders and GBC color
  correction.

## Settings

- **Appearance** - Graphite 2 dark and light surfaces, a Graphite accent, seven colour presets including neutral Gray (fifteen since 1.6.1, each with a shade for either theme), and cover accent. Gray adapts to dark/light themes; saved preset indices remain compatible. New configurations start without cover tint; saved choices are retained.
- **Settings controls** - filled selected segments, aligned title/switch rows and full-width explanations. Long Bluetooth battery details open separately without toggling the setting. Every accent has a visible name; date/time controls share the settings geometry.
- **Status bar** - compact 20px type and glyphs, a 24px battery and one neutral ink for normal states. High volume and low battery keep readable warnings; idle radios are dimmed. Local play/pause and sleep indicators are omitted, with their controls retained. Left, centre, right and hidden clocks support both time formats.
- **Playback surfaces** - the control centre and volume overlay share the mini-player's background and foreground, including cover accents. The standard player uses one flat canvas in both themes, also with cover tint. Retired Studio/Waveform layouts were removed in 1.4.2.
- **Open shade** - the status bar adopts the control centre's colours while it is open and restores the underlying page/artwork treatment on dismissal. Quick-control captions can use two lines. The compact floating volume pill keeps its existing dimensions.
- **Quiet idle UI** - unchanged quick-control colours and glyphs no longer request new frames. R1 reads touch events on demand while idle, retaining timed reading during contact, holds and scrolling; `[display] touch_events=0` restores timer polling. Other models retain their previous default.
- **Startup identity** - an atmospheric Rekkod Mod splash credits Sonix. Baseline JPEG assets are supplied for both panels and all three boot-theme slots; the startup mechanism is unchanged.
- **Shared navigation** - equal-size tiles with small line icons, consistent list rows and an Accent mini-player showing the track and artist. Missing-art colours stay tied to the album or folder across lists, queue and playback.
- **Prototype fidelity** - 34px prototype tile icons, bottom-aligned titles with reserved description space, live library counts, grouped navigation settings and 88px setting choices. Local builds can supply Segoe UI Regular/Semibold while retaining script fallbacks.
- **Album page** - a horizontal 156px cover header, album details and playback actions. The compact album preference remains available; text-size changes reflow the header and its track list.
- **Album context** - after the album header scrolls away, its title and menu remain available in the fixed header. Browsing another album does not change the playing track's mini-player, transport or flat playback colours.
- **Consistent secondary views** - service line icons, rounded loaded album artwork and a protected scrolling header; coloured file/book/carousel placeholders, 88px carousel/file rows and shared game-setting choices. Fast carousel release uses the latest panel position.
- **List gestures** - swipe a track left to toggle its favourite state, right to play it next; hold for the menu and append-to-queue action. Album swipes and queue removal/reordering keep their existing meanings.
- **Player Home gesture** - swipe up at least 48px from the bottom 96px of the
  full player to return to the main menu without interrupting playback. Quick
  flicks and modest diagonal movement work, including starts on transport
  buttons. Native taps remain available; a drag never also clicks a button.
  Short, horizontal and cancelled gestures stay in the player.
- **Charge-only screen** - a static Graphite 2 dark canvas, shared neutral/accent
  colours, Segoe semibold percentage and Rekkod Mod branding. Low charge uses a
  muted warning fill; unknown charge stays explicit. Power-key/cable behaviour,
  charge limits and the redraw-only-on-change policy are unchanged.
- **Now Playing** - an inset square sleeve, compact right-aligned Up Next, and audio-chain details in the menu. Lyrics and existing source controls remain available; 1.4.2 retains only the standard Graphite 2 arrangement.
- **Save the current stream** - Zvuk and Yandex Music offer Save to card directly in the playing track's menu, or a checked Saved state. The file goes to `Music/zvuk` or `Music/yandex`. The action retains the track selected when the menu opened and uses the existing download queue. Services without permanent downloads do not show this action.
- **Track metadata** - symmetric inner row padding keeps duration away from the edge. Long artist names shorten before the format and duration, including compact queue rows.
- **Feedback** - two-line Undo toasts pause their timeout while touched; long sheet messages scroll above the action buttons.
- **Control centre and forms** - 64px quick controls with shared colours and readable captions; captions retain tap/hold actions. Playlist and folder naming share the same field and keep the native keyboard.
- **Service recovery** - bounded, scrollable error explanations with fixed Retry/Sign in and saved-track actions. Zvuk and Yandex return to the failed list after sign-in; Zvuk groups library navigation, shows known collection counts and keeps Search in the header.
- **Screen** - brightness, screen-off timeout, double-tap to wake, screensaver,
  and 180° rotation with the touch rotated with it.
- **Screensaver** - choose to show the cover of the current playing track or pictures from the `Screensaver` folder.
  > Pictures need to be exactly 480x720 jpegs non progressive.

- **Power** - standby, LED behaviour, automatic power-off from thirty seconds to
  six hours, and a charge limit from 80 to 100 %.
- **Date and time** - set by hand and written to the RTC, 24-hour clock, and a
  time zone with its own standard and daylight choice.
- **Language** - English, Italiano, Deutsch, Español, Français, Russian, Chinese,
  Japanese. Titles and tags in Korean, Thai and Arabic are shown too, Arabic
  right to left.
- **Remap buttons** - the three media buttons and the two volume buttons, each
  assignable to nothing, play/pause, previous, next, volume up or volume down;
  one action puts the original assignment back.
- **Keyboard layout** - six layouts: English, Italian, German, Spanish, French
  and Russian.
- **Screenshots** - under More: volume up and the power key save the screen to
  the card.
- **System** - device, DAC, serial number, card space, OS version, firmware
  update from a `.upt` on the card, and factory reset.
- **Safe update handoff** - checked card sync and ordinary unmount before recovery;
  errors cancel the restart and restore local services. From alpha17, ordinary
  updates do not require a recovery hash or repair. The separately confirmed R1
  repair in `RECOVERY_R1.md` remains optional and identifies supported images
  strictly before any recovery write.
- **Developer options** - unlocked by tapping the build number: ADB, log to the
  card, database log, disabling the software volume attenuation, and a page of
  running processes and memory.
- **Bounded SD logging** - the main player log rotates at 8 MiB and retains one previous file. The normal writer limits output held in memory during startup or USB export to 32 KiB; concurrent fallback writes can briefly exceed that threshold. Explicit diagnostic log destinations keep their existing behavior.
