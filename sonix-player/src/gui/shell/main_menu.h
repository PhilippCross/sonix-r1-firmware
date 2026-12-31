#ifndef MAIN_MENU_H
#define MAIN_MENU_H

#include "gridpage.h"
#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

extern lv_obj_t *main_menu_screen;

void main_menu_init(gui_config_t *cfg);

// Stable IDs are stored as names, never as translated text or enum numbers.
typedef enum { HOME_MUSIC, HOME_STREAMING, HOME_NETWORKS, HOME_AUDIOBOOKS, HOME_SETTINGS, HOME_CONTINUE_BOOK, HOME_TIDAL, HOME_QOBUZ, HOME_RADIO, HOME_PODCASTS, HOME_SUBSONIC, HOME_YANDEX, HOME_ZVUK, HOME_MUSIC_ALL, HOME_MUSIC_ALBUMS, HOME_MUSIC_ARTISTS, HOME_MUSIC_ALBUM_ARTISTS, HOME_MUSIC_GENRES, HOME_MUSIC_YEARS, HOME_MUSIC_FAVOURITES, HOME_MUSIC_MOST_PLAYED, HOME_MUSIC_RECENT_ADDED, HOME_MUSIC_RECENT_PLAYED, HOME_MUSIC_PLAYLISTS, HOME_MUSIC_BROWSE, HOME_SEARCH, HOME_FILES, HOME_YANDEX_WAVE, HOME_YANDEX_LIKED, HOME_SPOTIFY, HOME_ZVUK_WAVE, HOME_DAC, HOME_METRONOME, HOME_GEARBOY, HOME_EBOOKS, HOME_FLAPPY, HOME_BT_DAC, HOME_PLUGINS, HOME_PLUGIN_1, HOME_PLUGIN_16 = HOME_PLUGIN_1 + 15, HOME_ITEM_COUNT } home_item_t;
#define HOME_CUSTOM_SLOTS 6 // tiles on one page of the home screen: two columns of three
#define HOME_TILE_LIMIT 18 // tiles the launcher will hold: three pages of six.  The names
			   // of them are kept in three settings of 127 characters, which are
			   // filled one after the other and read back the same way
int main_menu_count(void);
home_item_t main_menu_at(int position);
bool main_menu_contains(home_item_t item);
bool main_menu_available(home_item_t item);
const char *main_menu_tag(home_item_t item);
const lv_image_dsc_t *main_menu_icon(home_item_t item);
bool main_menu_move(home_item_t item, int position);
// Off the launcher and remembered as taken off, so a restart does not bring it
// back. The plain doing; what a finger asks for is main_menu_take_off().
void main_menu_hide(home_item_t item);
// The same, said in a toast that offers to undo it.
void main_menu_take_off(home_item_t item);
// The mode in which the tiles are moved about by hand (tileedit.h).
void main_menu_rearrange(void);
// Turns the row to the page this tile stands on.
void main_menu_turn_to(home_item_t item);
// The first page of tiles, for whoever sends the listener Home rather than back.
void main_menu_first_page(void);
// The tiles the player came with; the second one asks first.
void main_menu_reset(void);
void main_menu_ask_reset(void);
void main_menu_reload(void);
void main_menu_refresh(void);
// Visible Home/More network subtitle, from the existing GUI radio poll.
void main_menu_poll_network(void);
void main_menu_open_settings(void);
void main_menu_open_search(void);

// The pull that reaches past the left edge of the tile row asks for the search,
// which is not a page of the row but a page standing to its left. Watched on a
// pointer, there being nothing in the row left to scroll at that edge.
void main_menu_pointer(lv_indev_t *indev);
// Shared query/source controls. UI thread only.
void main_menu_search_header(lv_obj_t *screen, gui_config_t *cfg, home_item_t source);
void main_menu_search_scope_set(lv_obj_t *screen, home_item_t source);

// Which arrival the search page on the screen now stands for: pulled out from
// behind the launcher's tiles, or stepped onto from another page. A search page
// says so as it is opened. It matters because the two are left apart in one
// thing only, the way out -- and choosing another ground to search over is not a
// new arrival, so the sheet of scopes must hand on this rather than call it one.
// The heading of `screen` takes its place by it, so it is said before the page
// slides in as well as when it is there.
void main_menu_search_arrival(lv_obj_t *screen, bool from_launcher);
void main_menu_search_bind(lv_obj_t *screen, lv_obj_t *field);
const char *main_menu_search_query(void);
bool main_menu_get_entry(home_item_t item, grid_entry_t *out);
void main_menu_hold(lv_event_t *e);

// Whether the row of tiles is showing itself as rearrangeable.  The grid
// asks, because a tile tapped in that state opens nothing.
bool main_menu_edit_active(void);

// Which cell of the row a hand carrying `item` stands over at (x, y), -1 for
// none.  Asked by the harness, which cannot hold a finger down for the length
// of a hold; the launcher itself asks the same through the press it is in.
int main_menu_carry_offer(home_item_t item, int x, int y);

#endif
