#ifndef SVCUI_H
#define SVCUI_H

#include <stdbool.h>
#include <stddef.h>

#include "lvgl/lvgl.h"

#include "src/gui/shell/gui.h"
#include "src/system/playback/playlist.h"

// ---------------------------------------------------------------------------
// The small parts every streaming page shares in 2.0
//
// What the Radio, Subsonic, Yandex, Qobuz, Tidal, podcast and Downloads
// pages each built for themselves before -- the header's buttons, a group's
// heading, the plaque a row shows until it has a picture, the "Play next" /
// "Add to the end" with its toast -- once, so the services read as one
// interface. The list itself is svclist.h; the failed-load panel is
// streamerror.h. UI thread only; nothing here runs while it is not called.
// ---------------------------------------------------------------------------

// A button in the header, right of the title: slot 0 in the corner, slot 1
// to its left. The same 56 px target and spacing as the Music page's.
lv_obj_t *svcui_header_button(lv_obj_t *screen, gui_config_t *cfg, int slot, const lv_image_dsc_t *glyph, lv_event_cb_t cb, void *user);

// Such a button lit (in the accent) while what it starts is going on.
void svcui_header_button_light(lv_obj_t *button, bool on);
// Asks before the `count` tracks of a list are saved into `folder` on the card -- or,
// when they are being saved, before that is stopped. `no` when the question ends
// without a yes.
void svcui_save_list_ask(const char *folder, int count, bool saving, void (*yes)(void *), void (*no)(void *));

// The handoff's group heading -- "FAVOURITES · 3" -- as a line in a column of
// cards (a list draws its own, svclist.h). Mono caps in the secondary colour.
lv_obj_t *svcui_group(lv_obj_t *parent, const char *text);

// A section of a service's home: a card with its name, an optional subtitle
// (secondary; NULL for none) and the chevron, the whole card the button. The
// handoff's Subsonic and Yandex pages are a column of these.
lv_obj_t *svcui_nav_card(lv_obj_t *parent, const char *title, const char *subtitle, lv_event_cb_t cb, void *user);

// The column such a home is: full width under the title, the cards
// SX_CARD_GAP apart, scrolling when they do not fit.
lv_obj_t *svcui_column(lv_obj_t *screen, gui_config_t *cfg);

// A note under the cards: a sentence in the secondary colour, wrapping.
lv_obj_t *svcui_note(lv_obj_t *parent, const char *text);

// What a list says in place of rows when it has none: in the middle, where the
// library's lists say it. Hidden until it is needed.
lv_obj_t *svcui_empty(lv_obj_t *screen, gui_config_t *cfg);
void svcui_empty_show(lv_obj_t *empty, bool searched);

// The queue's button in the corner of a service's first page: beside the
// magnifier, or in its place while nobody is signed in and there is none.
void svcui_corner(lv_obj_t *queue, lv_obj_t *search, bool signed_in);

// The line under a playlist's name: whose it is, when that is known, and how
// many tracks it holds.
void svcui_playlist_line(const char *owner, int tracks, char *out, size_t size);

// "MP3 320 kbps", as the services name what they sent, with the unit of the
// language on the screen.
void svcui_format_name(char *format, size_t size);

// Asks before signing out: `service` and `account` as they are to be read.
void svcui_ask_sign_out(const char *service, const char *account, void (*sign_out)(void *user));

// The plaque colour for something without a picture yet: the cover tone at
// the hue `name` hashes to (a station, an album without art, a playlist).
lv_color_t svcui_tone(const char *name);
float svcui_hue(const char *name);

// Read-only source caption for cross-service screens. Cache ownership is an
// in-memory lookup; a local copy is shown as Card, without guessing its origin.
const char *svcui_track_source(const char *path);
void svcui_track_caption(const char *path, const char *detail, char *out, size_t size);

// "Play next" / "Add to the end of the queue" from a streaming row: the
// tracks (their files, or the cache paths their service fetches when they
// come up) go into the queue, the queue is written to the card once, and the
// toast says what went where -- with "Undo", which takes exactly those
// entries out again while they are still where they were put. `what` names
// them in the toast (a title, an album). Returns how many went in; a notice
// says so when none could.
int svcui_queue(const char *const *paths, int count, playlist_queue_where_t where, const char *what);

// The toast for a star turned on or off from a row, with "Undo" calling
// `undo(user)`. `on_key` / `off_key`: the translation keys of the two
// sentences, each with one %s for `what`.
void svcui_star_toast(bool on, const char *on_key, const char *off_key, const char *what, void (*undo)(void *user), void *user);

// A wait in the middle of a page, for a list or a track on its way: the
// spinner on a small plate, over the page, not blocking it (no veils). Shown and hidden
// by the page; one per screen.
lv_obj_t *svcui_spinner(lv_obj_t *screen);

// The bar of buttons between a list's title and its rows ("Save the album", the
// kinds of result, the like of an artist): pills from the left edge of the
// rows, hidden until the page shows it. The rows then start SVCUI_BAR_STEP lower.
#define SVCUI_BAR_STEP 72
lv_obj_t *svcui_bar(lv_obj_t *screen);

// A button of the bar; its label goes to `label_out` when the words change.
lv_obj_t *svcui_bar_button(lv_obj_t *bar, const char *key, lv_event_cb_t cb, void *user, lv_obj_t **label_out);

// What the bar says after its buttons, with a tick in the accent when `done`
// ("3 of 12 on the card"). NULL or "" says nothing.
lv_obj_t *svcui_bar_note(lv_obj_t *bar);
void svcui_bar_note_set(lv_obj_t *note, const char *text, bool done);

#endif /* SVCUI_H */
