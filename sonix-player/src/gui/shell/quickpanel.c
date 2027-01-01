#include "quickpanel.h"
#include "src/system/device/recoveryprep.h"

#include <stdio.h>
#include <string.h>

#include "src/gui/audio/dacpage.h"
#include "src/gui/audio/peqpage.h"
#include "src/gui/bluetooth/btsettings.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/library/audiobooks.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/settings/ccsettings.h"
#include "src/gui/settings/musicsettings.h"
#include "src/gui/settings/settings.h"
#include "src/gui/shell/confirm.h"
#include "src/gui/shell/gui.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/sx_glyph.h"
#include "src/gui/shell/sx_palette.h"
#include "src/gui/shell/sx_sheet.h"
#include "src/gui/shell/sx_styles.h"
#include "src/gui/shell/sx_motion.h"
#include "src/gui/shell/sx_tokens.h"
#include "src/gui/shell/theme.h"
#include "src/gui/shell/topbar.h"
#include "src/gui/shell/touch.h"
#include "src/gui/streaming/podcastpage.h"
#include "src/gui/wireless/airplay.h"
#include "src/gui/wireless/dlna.h"
#include "src/gui/wireless/sonixlink.h"
#include "src/gui/wireless/wifisettings.h"
#include "src/gui/wireless/wifitransfer.h"
#include "src/system/audio/alsa-controls.h"
#include "src/system/audio/eq.h"
#include "src/system/audio/usbdac.h"
#include "src/system/bluetooth/bluetooth.h"
#include "src/system/bluetooth/btreceiver.h"
#include "src/system/core/config.h"
#include "src/system/core/lang.h"
#include "src/system/device/power.h"
#include "src/system/device/system.h"
#include "src/system/net/wifi.h"
#include "src/system/net/wifitransfer.h"
#include "src/system/playback/audiobook.h"
#include "src/system/playback/device_state.h"
#include "src/system/playback/sleeptimer.h"
#include "src/system/remote/airplay.h"
#include "src/system/remote/dlna.h"
#include "src/system/remote/sonixlink.h"

// ---------------------------------------------------------------------------
// Sonix UI 2.0: the control centre
//
// An overlay at the top of the screen, under the status bar: one card
// with themed surfaces and round buttons four to a line,
// SX_CC_BTN across with their names under them, and the brightness slider.
// A tap on a button switches what it stands for (lit in the accent while on);
// a hold opens its page. It comes down from the status bar following the
// finger (topbar.c, player.c), and goes away with a swipe up of SX_CC_CLOSE_PX
// anywhere on it, or a tap anywhere off it.
//
// The page underneath darkens as the card comes down, following the finger:
// the darkening is a strip from the card's lower edge to the bottom of the
// screen, not a veil over the whole of it (see the note over dim_update).
//
// The brightness and the way into Settings sit at the top of the card, above
// the round buttons: the slider is the control reached for on the way past,
// and a line of circles under it stays a line of circles however far the card
// has come down.
//
// The first eight buttons show; with more in the panel (Settings > More >
// Control centre arranges up to sixteen), a handle under the slider stretches
// the card down to show them, by a drag or a tap; stretched, it has the way to
// that page beside the handle.
//
// Over the page of a mode that owns the player -- USB DAC, Wi-Fi transfer, the
// Bluetooth receiver -- the card comes down as well, with the brightness and
// what does not end the mode (see button_waits).
//
// The 1.2.5 panel's second card -- the track playing and its transport -- is
// gone: in 2.0 the mini player is under the card on every page, and the player
// has everything that card had.
//
// Costs nothing while shut: built once, its only timer (repainting the buttons
// that can change under it, line out with a jack pulled) runs while it is open.
// ---------------------------------------------------------------------------

#define PANEL_ANIM_MS SX_ANIM_SHEET_MS
#define PANEL_POLL_MS 700

#define CC_MARGIN 0	 // from the screen's sides
#define CC_TOP_GAP 0 // under the status bar
#define CC_RADIUS 24
#define CC_PAD 16
#define CC_BOTTOM_PAD 8
#define CC_CELL_H 128
#define CC_GAP 8	   // between the lines of buttons
#define CC_LABEL_GAP 8 // between a button and its name
#define CC_BUTTONS_PER_LINE 4
#define BRIGHT_ROW_H 72
// The plate the sun and the travel lie on: as tall as the player's own pill
// (SX_PILL_H), its corners pulled in as far as LVGL takes them so the ends are
// half-circles. The plate takes the width the Settings button leaves over, the
// travel what is left inside it.
#define BRIGHT_PLATE_H 52
#define BRIGHT_TRACK_H 8
#define BRIGHT_SUN_PX 30 // the sun's own size, the icon style's own
#define BRIGHT_KNOB_PAD 7
// The plate's ends are half-circles, and the sun and the disc of the travel sit
// on the centre of one each: the sun by this padding, the travel by ending on the
// centre, which is where its disc stands at the top of the range. The two keep
// the sizes the player gives them -- only their places answer the rounding.
#define BRIGHT_PLATE_PAD_L ((BRIGHT_PLATE_H - BRIGHT_SUN_PX) / 2)
// The disc comes to rest with its centre on the travel's last pixel, so the end
// of the travel is the middle of the plate's rounding, less the pixel the bar
// keeps for its own rounded end.
#define BRIGHT_PLATE_PAD_R (BRIGHT_PLATE_H / 2 - 1)
#define BRIGHT_PLATE_GAP 18 // past the sun: a knob's radius, plus its clearance
// The plate stands off the card's left edge by this: the card's own padding puts
// it flush with the sun's glyph, which reads as too tight a corner. The margin
// comes off the plate, not the line -- the Settings button keeps its place.
#define BRIGHT_PLATE_OFF 8
#define BRIGHT_ROW_GAP 16 // between the slider and the first line of circles, paid
						  // for by the card's own height
#define HANDLE_ROOM 24 // added under the slider when the card has a handle
#define HANDLE_W 160   // what a tap on the handle finds
#define EDIT_W ((card_w - HANDLE_W) / 2 - CC_PAD) // what the handle leaves of its line, on one side

// How tall a place in the grid is: the circle, the gap under it, and two lines
// for the name -- two because a name is allowed to break into two. A column
// taller than the place it stands in is clipped at both ends, which is what bit
// the top off every circle at the large text size; the circles themselves are
// the same size at any text. So this is asked of the font in force, and the card
// grows with the text instead of cutting into the buttons.
static int cc_cell_h(void) {
	return SX_CC_BTN + CC_LABEL_GAP + 2 * (int)lv_font_get_line_height(&font_ui_20);
}

// Colours follow the shared palette; the translucent full-screen pass is avoided.

static lv_obj_t *veil;	// the full screen behind the card: a tap target, never drawn
static lv_obj_t *dim;	// the band of page the card has not covered yet, darkened
static lv_obj_t *panel; // the card, parked above the top edge
static lv_obj_t *brightness_slider;
static lv_obj_t *bright_plate; // the rounded plate under the sun and the travel
static lv_obj_t *brightness_icon;
static lv_obj_t *settings_icon;
static lv_obj_t *mseb_btn, *eq_btn;
static lv_obj_t *wifi_btn, *bt_btn;
static lv_obj_t *fade_btn, *gain_btn;
static lv_obj_t *airplay_btn;
static lv_obj_t *lineout_btn;
static lv_obj_t *sonixlink_btn;
static lv_obj_t *peq_btn;
static lv_obj_t *dlna_btn;
static lv_obj_t *sleep_music_btn;
static lv_obj_t *wifi_transfer_btn;
static lv_obj_t *gapless_btn;
static lv_obj_t *vlimit_btn;
static lv_obj_t *dac_btn;
static lv_obj_t *filter_btn;

// ---------------------------------------------------------------------------
// Which buttons the panel carries, and where
//
// Kept as names rather than as indices so that adding a button later joins a
// saved layout instead of shifting everything after it. The grid and the list
// of the ones left out together account for every button exactly once,
// whatever the config file says.
// ---------------------------------------------------------------------------

// Three tables and not one struct of tuples, because the columns are read by
// different things and only some of them are text. The keys are what the
// config file carries and must never be retranslated or renamed; the tags are
// what the settings page puts on screen, and the labels the short names under
// the circles. The keys stay out of the language files, where they never
// belonged.
static const char *const button_key[QP_BTN_COUNT] = {
	[QP_BTN_WIFI] = "wifi", [QP_BTN_BLUETOOTH] = "bluetooth", [QP_BTN_AIRPLAY] = "airplay", [QP_BTN_MSEB] = "mseb", [QP_BTN_EQ] = "eq", [QP_BTN_FADE] = "fade", [QP_BTN_GAIN] = "gain", [QP_BTN_LINEOUT] = "lineout", [QP_BTN_SONIXLINK] = "sonixlink", [QP_BTN_PEQ] = "peq", [QP_BTN_DLNA] = "dlna", [QP_BTN_SLEEP] = "sleep", [QP_BTN_WIFI_TRANSFER] = "wifi_transfer", [QP_BTN_GAPLESS] = "gapless", [QP_BTN_VOLUME_LIMIT] = "volume_limit", [QP_BTN_DAC] = "dac", [QP_BTN_DAC_FILTER] = "dac_filter",
};

static const char *const button_tag[QP_BTN_COUNT] = {
	[QP_BTN_WIFI] = "wi_fi", [QP_BTN_BLUETOOTH] = "bluetooth", [QP_BTN_AIRPLAY] = "airplay", [QP_BTN_MSEB] = "mseb", [QP_BTN_EQ] = "equaliser", [QP_BTN_FADE] = "fade", [QP_BTN_GAIN] = "gain", [QP_BTN_LINEOUT] = "quickpanel_line_out", [QP_BTN_SONIXLINK] = "sonixlink", [QP_BTN_PEQ] = "peq", [QP_BTN_DLNA] = "dlna", [QP_BTN_SLEEP] = "np_sleep", [QP_BTN_WIFI_TRANSFER] = "wifitransfer_title", [QP_BTN_GAPLESS] = "musicsettings_gapless_playback", [QP_BTN_VOLUME_LIMIT] = "musicsettings_volume_limit", [QP_BTN_DAC] = "quickpanel_dac_mode", [QP_BTN_DAC_FILTER] = "musicsettings_filters",
};

// Under the circles: a word or two, at most the width of a quarter of the card.
static const char *const button_label[QP_BTN_COUNT] = {
	[QP_BTN_WIFI] = "qp_label_wifi", [QP_BTN_BLUETOOTH] = "qp_label_bluetooth", [QP_BTN_AIRPLAY] = "qp_label_airplay", [QP_BTN_MSEB] = "qp_label_mseb", [QP_BTN_EQ] = "qp_label_eq", [QP_BTN_FADE] = "qp_label_fade", [QP_BTN_GAIN] = "qp_label_gain", [QP_BTN_LINEOUT] = "qp_label_lineout", [QP_BTN_SONIXLINK] = "qp_label_sonixlink", [QP_BTN_PEQ] = "qp_label_peq", [QP_BTN_DLNA] = "qp_label_dlna", [QP_BTN_SLEEP] = "qp_label_sleep", [QP_BTN_WIFI_TRANSFER] = "qp_label_wifi_transfer", [QP_BTN_GAPLESS] = "qp_label_gapless", [QP_BTN_VOLUME_LIMIT] = "qp_label_volume_limit", [QP_BTN_DAC] = "qp_label_dac", [QP_BTN_DAC_FILTER] = "qp_label_dac_filter",
};

static uint8_t slots[QP_SLOT_COUNT]; // the grid, QP_BTN_NONE where it is empty
static uint8_t hidden[QP_BTN_COUNT]; // the buttons that are not in the grid
static uint8_t hidden_n;
static bool order_loaded;

// Set while a long press opens a page, so the click that ends the same press
// does not also toggle the effect.
static bool long_press_consumed;
static bool panel_open;
static int open_y; // the card's top while it is down, under the status bar
static int card_w;
static int dim_screen_h; // how far down the darkening reaches; the screen's height

// The measures of the grid. A place is a quarter of the card inside its padding;
// the larger text takes a little from the padding and from the room between the
// places, since the longest names are a single word, and a word has only its own
// place to be in. The lines stand closer where the whole of a stretched card would
// not fit on the screen: the larger text on the shorter panel.
static int cell_w;
static int col_gap = CC_GAP;
static int line_gap = CC_GAP;
static int bright_gap = BRIGHT_ROW_GAP; // under the slider

static int grid_pad(void) { return fonts_large_text() ? 6 : CC_PAD; }
static int grid_w(void) { return card_w - 2 * grid_pad(); }

static void grid_measure(void) {
	const int lines = QP_SLOT_COUNT / CC_BUTTONS_PER_LINE;
	col_gap = fonts_large_text() ? CC_GAP / 2 : CC_GAP;
	cell_w = (grid_w() - (CC_BUTTONS_PER_LINE - 1) * col_gap) / CC_BUTTONS_PER_LINE;
	int tall = open_y + CC_RADIUS + CC_PAD + BRIGHT_ROW_H + BRIGHT_ROW_GAP + lines * (cc_cell_h() + CC_GAP) - CC_GAP + HANDLE_ROOM + CC_BOTTOM_PAD;
	int over = LV_MAX(tall - dim_screen_h, 0);
	line_gap = LV_MAX(CC_GAP - (over + lines - 2) / (lines - 1), 0);
	over -= (lines - 1) * (CC_GAP - line_gap);
	bright_gap = BRIGHT_ROW_GAP - LV_MAX(over, 0); // the slider's own line has air to give
}

// Interactive drag state: where the card was when the finger went down.
static bool drag_active;
static int drag_from_y;
static uint32_t drag_begin_ms;

// A gesture this fast decides by its direction rather than by how far it got:
// a flick is over long before it has covered the distance a deliberate drag
// is measured against. The floor keeps the wobble of a tap out of it.
#define FLICK_MIN_PX 40
#define FLICK_SPEED_PX_S 500

// How far a drag down from the status bar has to bring the card before the
// release keeps it down rather than sending it back. Upwards, on the card,
// it is the handoff's SX_CC_CLOSE_PX.
#define DRAG_OPEN_PX 100

// ---------------------------------------------------------------------------
// The stretch of the card
//
// The card shows the first QP_SLOT_VISIBLE buttons. When the panel holds more,
// a handle sits under the brightness slider, and a drag down on the card (or a
// tap on the handle) stretches it downwards over the page: the buttons past the
// eighth open up below the first two lines, as further lines of the same grid,
// while the slider at the top stays where it is. A drag up folds it back before
// a second one carries the card away.
// ---------------------------------------------------------------------------

static lv_obj_t *quick_row;		// the first QP_SLOT_VISIBLE buttons
static lv_obj_t *extra_clip;	// the window the stretch opens, under the first lines
static lv_obj_t *extra_row;		// the rest, inside that window
static lv_obj_t *bright_row;	// the slider and Settings, above the grid
static lv_obj_t *expand_handle; // the line under the slider, and a tap target
static lv_obj_t *edit_btn;		// on that line: the way to the page that arranges the buttons
static int card_h_rest;			// the card's height with nothing past the eighth
static int card_h_base;			// the card's height at rest, handle room included
static int expand_full;			// how far the card stretches; 0 when nothing is past the eighth
static int expand_h;			// how far it is stretched now
static int expand_from;			// where a drag found it
static uint32_t expand_begin_ms;

// Set once a press has moved the card, so the click that ends the same press
// does not also fold the card from its handle.
static bool press_dragged;

static lv_timer_t *poll_timer;

bool quickpanel_is_open(void) { return panel_open; }

// The drag is its own state: `panel_open` only answers once the finger has
// lifted and the card has been handed to whichever end it decided on.
bool quickpanel_drag_active(void) { return drag_active; }

static void refresh_audio_buttons(void);

static void poll_cb(lv_timer_t *timer) {
	(void)timer;
	// The circles can be turned off by something other than a tap while the
	// panel is open -- line out ends when its jack is pulled or when Bluetooth
	// takes the sound.
	refresh_audio_buttons();
}

// Where the card waits while it is shut: its whole height above the top edge,
// whatever it is stretched to. The height as set, not as last laid out: a
// stretch changes it in the same breath as this is asked.
static int parked_y(void) { return -(int)lv_obj_get_style_height(panel, LV_PART_MAIN) - 4; }

// How dark the page is allowed to get with the card fully down. A band of black
// over a page reads as the card being in front of it; past this the page starts
// to look like it is switching off rather than resting.
#define DIM_MAX_OPA 150

// ...and in how many steps it gets there. Each step repaints everything under the
// card, page and all; between two of them a frame paints the card and the strip
// its edge has left. Few enough to spare most of the frames, enough that the page
// goes dark rather than being switched from one shade to another.
#define DIM_STEPS 6

static int dim_top; // the band starts here and ends at the bottom of the screen
static int dim_opa; // 0: nothing is darkened

static void dim_draw_cb(lv_event_t *e) {
	if (!dim_opa) {
		return;
	}
	lv_draw_rect_dsc_t dsc;
	lv_draw_rect_dsc_init(&dsc);
	dsc.bg_color = lv_color_black();
	dsc.bg_opa = (lv_opa_t)dim_opa;
	const lv_area_t band = {0, dim_top, lv_obj_get_width(dim) - 1, dim_screen_h - 1};
	lv_draw_rect(lv_event_get_layer(e), &dsc, &band);
}

static void dim_invalidate(int from, int to) {
	if (from >= to) {
		return;
	}
	const lv_area_t gone = {0, from, lv_obj_get_width(dim) - 1, to - 1};
	lv_obj_invalidate_area(dim, &gone);
}

static void dim_set(int top, int opa) {
	int was_top = dim_opa ? dim_top : dim_screen_h;
	int now_top = opa ? top : dim_screen_h;
	if (opa == dim_opa) {
		dim_invalidate(LV_MIN(was_top, now_top), LV_MAX(was_top, now_top));
	} else {
		dim_invalidate(LV_MIN(was_top, now_top), dim_screen_h);
	}
	dim_top = top;
	dim_opa = opa;
}

// Darkens what the card has not covered, in step with the card's descent: a band
// of black from the card's lower edge to the bottom of the screen, at an opacity
// that grows with how far the card has come down, so the page is barely touched
// under a card an inch into its pull and properly quiet once it is down.
//
// An object of its own that stands still and draws the band itself: one that was
// moved and resized with the card's edge had all of it repainted, page included,
// on every frame of the slide, on a CPU that is also feeding the DAC. And only the
// band rather than the whole screen: the part behind the card is never seen, yet
// would be blended anyway.
//
// Called wherever the card's edge moves: the animated slide, the finger, the
// stretch of the card over the page.
static void dim_update(void) {
	if (!dim || !panel) {
		return;
	}
	// Where the card was just put: lv_obj_get_y() says where it was last laid out,
	// a frame behind, and left a bright strip under a card moving up.
	int bottom = (int)lv_obj_get_style_y(panel, LV_PART_MAIN) + (int)lv_obj_get_style_height(panel, LV_PART_MAIN);
	if (bottom >= dim_screen_h) {
		dim_set(0, 0);
		return;
	}
	if (bottom < 0) {
		bottom = 0;
	}
	// Shut, the card's edge waits four pixels above the screen; open, it rests at
	// open_y plus the folded card's height. The stretch carries it past that, so
	// this measures how far the edge has come rather than which end it is at.
	int reach = open_y + card_h_rest + 4;
	int done = bottom + 4;
	if (done > reach) {
		done = reach;
	}
	int step = (DIM_STEPS * done + reach / 2) / reach;
	// The card's corners are rounded, and its background does not paint the
	// triangles outside them, so a band starting at the card's bottom edge left
	// those two triangles at full brightness: bright nicks at the corners of the
	// card, right where the darkening was supposed to hand the page over. The
	// band therefore starts a corner's height higher. The card is opaque and
	// draws over all of that except the triangles it never painted.
	int top = bottom - (CC_RADIUS + 2);
	if (top < 0) {
		top = 0;
	}
	dim_set(top, DIM_MAX_OPA * step / DIM_STEPS);
}

// ---------------------------------------------------------------------------
// open / close
// ---------------------------------------------------------------------------

// The full-screen object behind the card has no background: it exists only to
// collect the tap that closes the card, and LVGL does not draw a background it
// cannot see.
//
// It must stay that way. The darkening of the page is a band of its own, under
// the card -- see dim_update.
static void anim_y_cb(void *obj, int32_t v) {
	lv_obj_set_y((lv_obj_t *)obj, v);
	dim_update();
}

// True when the card raised the status bar itself and so has to put it away
// again. That happens exactly when the control centre is opened from the
// player, the one page that hides the bar.
static bool raised_topbar;

static void fit_button_labels(void);

// Three circles say more than what they are: the network, the headphones, and
// what the sleep timer has left. What each says now, as it was given: the label
// itself may be holding it cut short.
enum { LIVE_WIFI, LIVE_BLUETOOTH, LIVE_SLEEP, LIVE_COUNT };
static char live_name[LIVE_COUNT][96];

// Restores whatever the page underneath had. Called when the card has finished
// sliding away, not when it starts: the bar has to stay up for the whole slide.
//
// The bar goes back down only if the player is still the thing underneath. A
// long press on one of the icons closes the player and loads a page while this
// slide is still running, and a page keeps its status bar.
static void restore_topbar(void) {
	topbar_set_control_panel(false);
	if (raised_topbar) {
		raised_topbar = false;
		if (player_sheet_is_open()) {
			topbar_set_hidden(true);
		}
	}
}

static void hide_when_parked_cb(lv_anim_t *a) {
	(void)a;
	if (!panel_open) {
		dim_set(0, 0);
		lv_obj_set_hidden(veil, true);
		restore_topbar();
	}
}

static void panel_slide_to(int y, bool animate) {
	lv_anim_delete(panel, anim_y_cb); // never race a previous slide
	if (!animate) {
		lv_obj_set_y(panel, y);
		dim_update();
		if (!panel_open) {
			lv_obj_set_hidden(veil, true);
			restore_topbar();
		}
		return;
	}
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, panel);
	lv_anim_set_exec_cb(&a, anim_y_cb);
	lv_anim_set_values(&a, lv_obj_get_y(panel), y);
	lv_anim_set_duration(&a, PANEL_ANIM_MS);
	lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
	lv_anim_set_completed_cb(&a, hide_when_parked_cb);
	sx_anim_start(&a);
}

// ---------------------------------------------------------------------------
// Stretching the card (see the note over quick_row)
// ---------------------------------------------------------------------------

static void edit_update(void);

static void expand_set(int h) {
	if (!panel) {
		return;
	}
	if (h > expand_full) {
		h = expand_full;
	}
	if (h < 0) {
		h = 0;
	}
	expand_h = h;
	lv_obj_set_height(panel, card_h_base + h);
	lv_obj_set_height(extra_clip, h);
	lv_obj_set_hidden(extra_clip, h == 0);
	edit_update();
	dim_update(); // the card's lower edge moved, so the band under it does too
}

static void expand_anim_cb(void *obj, int32_t v) {
	(void)obj;
	expand_set((int)v);
}

static void expand_to(int h, bool animate) {
	if (!panel) {
		return;
	}
	lv_anim_delete(panel, expand_anim_cb);
	if (!animate) {
		expand_set(h);
		return;
	}
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, panel);
	lv_anim_set_exec_cb(&a, expand_anim_cb);
	lv_anim_set_values(&a, expand_h, h);
	lv_anim_set_duration(&a, PANEL_ANIM_MS);
	lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
	lv_anim_start(&a);
}

static void expand_drag_begin(void) {
	lv_anim_delete(panel, expand_anim_cb);
	expand_from = expand_h;
	expand_begin_ms = lv_tick_get();
}

static void expand_drag_update(int dy) { expand_set(expand_from + dy); }

// Past halfway it stays stretched, short of it it folds back; a flick goes the
// way it was flicked, as the card's own drag does.
static void expand_drag_end(void) {
	int travel = expand_h - expand_from;
	bool open = expand_h * 2 > expand_full;
	uint32_t elapsed = lv_tick_elaps(expand_begin_ms);
	int distance = travel > 0 ? travel : -travel;
	if (elapsed > 0 && distance >= FLICK_MIN_PX && (distance * 1000) / (int)elapsed >= FLICK_SPEED_PX_S) {
		open = travel > 0;
	}
	expand_to(open ? expand_full : 0, true);
}

static void expand_handle_clicked_cb(lv_event_t *e) {
	(void)e;
	if (press_dragged) {
		return;
	}
	expand_to(expand_h > 0 ? 0 : expand_full, true);
}

// Everything the card has to freshen before it becomes visible, whether it is
// being animated in or dragged in a pixel at a time.
static void panel_prepare(void) {
	long max = power_get_max_brightness();
	if (max <= 0) {
		max = 100;
	}
	long floor = max / 20 > 0 ? max / 20 : 1;
	lv_slider_set_range(brightness_slider, (int32_t)floor, (int32_t)max);
	long value = power_get_brightness();
	if (value < floor) {
		value = max;
	}
	lv_slider_set_value(brightness_slider, (int32_t)value, LV_ANIM_OFF);
	// The accent may have changed since the card was last down (a new cover).
	lv_obj_set_style_bg_color(brightness_slider, sx_pal()->mini_action, LV_PART_INDICATOR);
	lv_obj_set_style_bg_color(brightness_slider, sx_pal()->mini_action, LV_PART_KNOB);

	// Another language since the card was last down: other names to fit.
	static char fitted_for[32];
	if (strcmp(fitted_for, lang_current()) != 0) {
		snprintf(fitted_for, sizeof(fitted_for), "%s", lang_current());
		memset(live_name, 0, sizeof(live_name)); // written over by the new language's
		fit_button_labels();
	}
	refresh_audio_buttons();

	// The card always comes in folded.
	expand_to(0, false);

	lv_obj_set_hidden(veil, false);
	lv_obj_move_foreground(veil);

	// The player hides the status bar so artwork can run to the top edge. The
	// control centre needs it back: the clock, battery and volume belong with
	// these controls.
	if (topbar_is_hidden()) {
		raised_topbar = true;
		topbar_set_hidden(false);
	}

	// The bar is also restacked above the card, which slides in from under it.
	topbar_set_control_panel(true);
	topbar_bring_to_front();
}

bool quickpanel_blocked(void) { return recovery_prep_active(); }

// Whether the device is a USB sound card, a Wi-Fi file server or a Bluetooth
// receiver just now. It is not playing anything then, and the page it is that on
// stays in front: leaving the page ends the mode, which that page asks about.
//
// The transfer answers with the switch rather than with the server: killing
// thttpd takes a moment and the answer about the process is cached on top of
// that, so the process would say "on" for seconds after the page said it was off.
static bool in_a_mode(void) { return usbdac_is_active() || wifitransfer_get_enabled() || btreceiver_is_active(); }

// What a button may not do over such a page: open another one (nearly every hold
// does), start something that wants the sound, or take away the radio the mode is
// carried by. The switches of the sound work as anywhere.
static bool button_waits(quickpanel_button_t which, bool held) {
	if (!in_a_mode()) {
		return false;
	}
	switch (which) {
	case QP_BTN_GAIN:
	case QP_BTN_LINEOUT:
		return false; // no page behind these
	case QP_BTN_MSEB:
	case QP_BTN_EQ:
	case QP_BTN_PEQ:
	case QP_BTN_FADE:
	case QP_BTN_GAPLESS:
	case QP_BTN_VOLUME_LIMIT:
	case QP_BTN_DAC_FILTER:
		return held;
	case QP_BTN_WIFI:
		return held || wifitransfer_get_enabled();
	case QP_BTN_BLUETOOTH:
		return held || btreceiver_is_active();
	case QP_BTN_WIFI_TRANSFER:
		return held || !wifitransfer_get_enabled(); // off is off, from here too
	default:
		return true;
	}
}

void quickpanel_open(void) {
	if (!panel || panel_open || quickpanel_blocked()) {
		return;
	}
	panel_open = true;
	panel_prepare();
	lv_obj_set_y(panel, parked_y());
	dim_update(); // shut again means nothing darkened, whatever the last pull left
	lv_timer_resume(poll_timer);
	panel_slide_to(open_y, true);
}

void quickpanel_close(void) {
	if (!panel || !panel_open) {
		return;
	}
	panel_open = false;
	lv_timer_pause(poll_timer);
	panel_slide_to(parked_y(), true);
}

// ---------------------------------------------------------------------------
// Following the finger: the gesture moves the card directly, and only the last
// stretch after the release is animated.
// ---------------------------------------------------------------------------

void quickpanel_drag_begin(void) {
	if (!panel || drag_active) {
		return;
	}
	lv_anim_delete(panel, anim_y_cb);
	drag_active = true;
	if (!panel_open) {
		panel_prepare();
		lv_obj_set_y(panel, parked_y());
		dim_update();
		lv_timer_resume(poll_timer);
	}
	drag_from_y = lv_obj_get_y(panel);
	drag_begin_ms = lv_tick_get();
}

void quickpanel_drag_update(int dy) {
	if (!drag_active) {
		return;
	}
	int y = drag_from_y + dy;
	if (y > open_y) {
		y = open_y;
	}
	if (y < parked_y()) {
		y = parked_y();
	}
	lv_obj_set_y(panel, y);
	dim_update();
}

void quickpanel_drag_end(void) {
	if (!drag_active) {
		return;
	}
	drag_active = false;
	lv_obj_update_layout(panel);

	// A fixed stretch of travel decides the outcome: down from the status bar
	// DRAG_OPEN_PX, up on the card the handoff's SX_CC_CLOSE_PX.
	int y = lv_obj_get_y(panel);
	int travel = y - drag_from_y;
	bool was_open = drag_from_y >= open_y;
	bool open = was_open ? travel > -SX_CC_CLOSE_PX : travel > DRAG_OPEN_PX;

	// Unless it was a flick, which is over long before it has covered that much.
	// Then only the direction counts.
	uint32_t elapsed = lv_tick_elaps(drag_begin_ms);
	int distance = travel > 0 ? travel : -travel;
	if (elapsed > 0 && distance >= FLICK_MIN_PX && (distance * 1000) / (int)elapsed >= FLICK_SPEED_PX_S) {
		open = travel > 0;
	}

	panel_open = open;
	if (open) {
		lv_timer_resume(poll_timer);
	} else {
		lv_timer_pause(poll_timer);
	}
	panel_slide_to(open ? open_y : parked_y(), true);
}

static void veil_clicked_cb(lv_event_t *e) {
	(void)e;
	if (!press_dragged) { // the end of a swipe that has already decided
		quickpanel_close();
	}
}

// The upward half of the gesture: a drag up anywhere on the card carries it
// back out, following the finger. With buttons past the eighth, a drag down
// stretches the card instead, and a drag up on a stretched card folds it before
// anything carries the card away.
//
// A drag up on the page beside or under the card takes it away as well, and
// whole, however far it is stretched: as a tap there does.
static void panel_drag_cb(lv_event_t *e) {
	static lv_point_t start;
	static bool tracking;
	static enum { DRAG_NONE, DRAG_SHEET, DRAG_CARD } engaged;

	lv_indev_t *indev = lv_indev_active();
	if (!indev) {
		return;
	}
	lv_event_code_t code = lv_event_get_code(e);

	if (quickpanel_blocked()) {
		return;
	}

	if (code == LV_EVENT_PRESSED) {
		lv_indev_get_point(indev, &start);
		tracking = panel_open;
		engaged = DRAG_NONE;
		press_dragged = false;
		return;
	}
	if (!tracking) {
		return;
	}

	lv_point_t p;
	lv_indev_get_point(indev, &p);
	int dy = p.y - start.y;

	if (code == LV_EVENT_PRESSING) {
		if (engaged == DRAG_NONE) {
			bool on_card = lv_event_get_current_target(e) == panel;
			if (dy <= -8) {
				engaged = on_card && expand_h > 0 ? DRAG_CARD : DRAG_SHEET;
			} else if (on_card && dy >= 8 && expand_full > 0 && expand_h < expand_full) {
				engaged = DRAG_CARD;
			} else {
				return; // not a drag yet, or a drag down with nothing to uncover
			}
			press_dragged = true;
			if (engaged == DRAG_CARD) {
				expand_drag_begin();
			} else {
				quickpanel_drag_begin();
			}
		}
		if (engaged == DRAG_CARD) {
			expand_drag_update(dy);
		} else {
			quickpanel_drag_update(dy);
		}
		return;
	}

	if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
		tracking = false;
		if (engaged == DRAG_CARD) {
			expand_drag_end();
		} else if (engaged == DRAG_SHEET) {
			quickpanel_drag_end();
		}
		engaged = DRAG_NONE;
	}
}

// ---------------------------------------------------------------------------
// brightness
// ---------------------------------------------------------------------------

static void brightness_changed_cb(lv_event_t *e) {
	(void)e;
	power_set_brightness(lv_slider_get_value(brightness_slider));
}

static void brightness_released_cb(lv_event_t *e) {
	(void)e;
	config_set_int("screen", "brightness", (int)lv_slider_get_value(brightness_slider));
	config_save();
}

// ---------------------------------------------------------------------------
// the order of the round buttons
// ---------------------------------------------------------------------------

// What an empty place in the grid is written as.
#define QP_SLOT_EMPTY_KEY "-"

// A list is written as two keys of at most eight names each -- `order` and
// `order_more`, `hidden` and `hidden_more` -- because a setting holds 127
// characters and sixteen names do not fit in them. Eight of the longest do,
// with room to spare.
#define QP_LIST_SPLIT 8

// Reads one comma-separated list of button names into `out`, keeping only names
// that are still buttons and dropping the ones already taken by an earlier
// list. A truncated or hand-mangled setting therefore costs the names it
// mangled and nothing else. "-" is kept as an empty place, which is how the
// grid's gaps survive a restart.
static uint8_t parse_list(const char *saved, uint8_t *out, uint8_t cap, bool *placed) {
	uint8_t n = 0;
	const char *p = saved ? saved : "";

	while (*p && n < cap) {
		while (*p == ',' || *p == ' ') {
			p++;
		}
		const char *start = p;
		while (*p && *p != ',') {
			p++;
		}
		size_t len = (size_t)(p - start);
		while (len > 0 && start[len - 1] == ' ') {
			len--;
		}
		if (len == strlen(QP_SLOT_EMPTY_KEY) && strncmp(QP_SLOT_EMPTY_KEY, start, len) == 0) {
			out[n++] = QP_BTN_NONE;
			continue;
		}
		if ((len == 11 && !strncmp(start, "sleep_music", len)) || (len == 15 && !strncmp(start, "sleep_audiobook", len)) || (len == 13 && !strncmp(start, "sleep_podcast", len))) {
			start = "sleep";
			len = 5;
		}
		for (int i = 0; i < QP_BTN_COUNT && len; i++) {
			if (placed[i] || strlen(button_key[i]) != len || strncmp(button_key[i], start, len) != 0) {
				continue;
			}
			placed[i] = true;
			out[n++] = (uint8_t)i;
			break;
		}
	}
	return n;
}

// The layout the config file is written in.
//
//   1  no grid and no list of the ones left out; every button was in the panel
//   2  a visible list and a hidden list, crossfade out and SonixLink in its place
//   3  a grid of eight places that can be empty
//   4  a grid of sixteen places, written without the empty ones at its end and
//      split over two keys each (see QP_LIST_SPLIT)
//
// A file older than the current version is brought forward on the way in: at 1
// crossfade leaves the panel and SonixLink takes the place it had, and below 4
// the list is poured into the first eight places, anything past the eighth
// going out with the rest. The other eight start empty: the panel a file of
// that age describes is the panel it keeps.
//
// Nothing is written here. The move is worked out again at every start until
// the page is used, and then saved with the rest -- a boot that changes nothing
// has no business writing to the card.
#define QP_LAYOUT_VERSION 4

static void order_load(void) {
	if (order_loaded) {
		return;
	}
	order_loaded = true;

	// A panel nobody has arranged -- nothing in the file at all, which is every
	// player until the settings page is used -- gets 2.0's: Wi-Fi, Bluetooth,
	// AirPlay, MSEB, EQ, the volume limit, the DAC and its filter in front,
	// and what 1.2.5 had in front besides (gain, line out, SonixLink) with the
	// parametric EQ behind the handle, so nothing that was a tap away goes
	// further. The rest wait among the unused ones.
	const char *saved_order = config_get_copy("quickpanel", "order", "", (char[CONFIG_VALUE_SIZE]){0}, CONFIG_VALUE_SIZE);
	const char *saved_hidden = config_get_copy("quickpanel", "hidden", "", (char[CONFIG_VALUE_SIZE]){0}, CONFIG_VALUE_SIZE);
	if ((!saved_order || !saved_order[0]) && (!saved_hidden || !saved_hidden[0])) {
		static const uint8_t FRESH[] = {
			QP_BTN_WIFI, QP_BTN_BLUETOOTH, QP_BTN_SLEEP, QP_BTN_AIRPLAY, QP_BTN_MSEB, QP_BTN_EQ, QP_BTN_VOLUME_LIMIT, QP_BTN_DAC, QP_BTN_DAC_FILTER, QP_BTN_GAIN, QP_BTN_LINEOUT, QP_BTN_SONIXLINK, QP_BTN_PEQ,
		};
		bool used[QP_BTN_COUNT] = {false};
		int at = 0;
		for (size_t i = 0; i < sizeof(FRESH); i++) {
			slots[at++] = FRESH[i];
			used[FRESH[i]] = true;
		}
		while (at < QP_SLOT_COUNT) {
			slots[at++] = QP_BTN_NONE;
		}
		hidden_n = 0;
		for (int i = 0; i < QP_BTN_COUNT; i++) {
			if (!used[i]) {
				hidden[hidden_n++] = (uint8_t)i;
			}
		}
		return;
	}

	long saved_version = config_get_int("quickpanel", "layout", 1);
	int grid = saved_version < 4 ? QP_SLOT_VISIBLE : QP_SLOT_COUNT;

	bool placed[QP_BTN_COUNT] = {false};

	// Long enough for a saved grid of empty places plus every button the file
	// never mentioned, which is the worst a hand-edited file can produce.
	uint8_t line[QP_SLOT_COUNT + QP_BTN_COUNT];
	uint8_t line_n = parse_list(config_get_copy("quickpanel", "order", "", (char[CONFIG_VALUE_SIZE]){0}, CONFIG_VALUE_SIZE), line, QP_LIST_SPLIT, placed);
	if (saved_version >= 4) {
		line_n += parse_list(config_get_copy("quickpanel", "order_more", "", (char[CONFIG_VALUE_SIZE]){0}, CONFIG_VALUE_SIZE), line + line_n, (uint8_t)(QP_SLOT_COUNT - line_n), placed);
	}
	hidden_n = parse_list(config_get_copy("quickpanel", "hidden", "", (char[CONFIG_VALUE_SIZE]){0}, CONFIG_VALUE_SIZE), hidden, QP_BTN_COUNT, placed);
	hidden_n += parse_list(config_get_copy("quickpanel", "hidden_more", "", (char[CONFIG_VALUE_SIZE]){0}, CONFIG_VALUE_SIZE), hidden + hidden_n, (uint8_t)(QP_BTN_COUNT - hidden_n), placed);

	// Anything the file did not mention: a fresh install, or a button that did
	// not exist when it was written. It goes into the panel, because a control
	// nobody has decided about is better offered than hidden -- except the two
	// below, and the grid is already full without them.
	for (int i = 0; i < QP_BTN_COUNT; i++) {
		if (placed[i]) {
			continue;
		}
		// Crossfade, which the migration below is taking out on purpose, and the
		// buttons that arrive into a panel already holding eight: DLNA, the three
		// sleep control, Wi-Fi transfer and gapless. Appending them would change a
		// panel nobody asked to change, so they wait among the unused ones, where
		// the settings page shows them.
		bool waits = i == QP_BTN_DLNA || i == QP_BTN_SLEEP || i == QP_BTN_WIFI_TRANSFER || i == QP_BTN_GAPLESS || i == QP_BTN_VOLUME_LIMIT || i == QP_BTN_DAC || i == QP_BTN_DAC_FILTER;
		if ((saved_version < 2 && i == QP_BTN_FADE) || waits) {
			hidden[hidden_n++] = (uint8_t)i;
		} else {
			line[line_n++] = (uint8_t)i;
		}
	}

	if (saved_version < 2) {
		// Crossfade out, SonixLink into the place it held. By name and not by
		// index, because the saved order is the user's and not the built-in one.
		for (int i = 0; i < line_n; i++) {
			if (line[i] != QP_BTN_FADE) {
				continue;
			}
			line[i] = QP_BTN_SONIXLINK;
			hidden[hidden_n++] = QP_BTN_FADE;

			// SonixLink was appended a moment ago as an unmentioned button; now
			// that it has a place of its own, that copy has to go.
			for (int j = i + 1; j < line_n; j++) {
				if (line[j] == QP_BTN_SONIXLINK) {
					memmove(&line[j], &line[j + 1], (size_t)(line_n - j - 1));
					line_n--;
					break;
				}
			}
			break;
		}
	}

	// Into the grid. From version 3 on the list already carries the empty
	// places as QP_BTN_NONE, so this is a copy; below it, it is the pour.
	int at = 0;
	for (int i = 0; i < line_n && at < grid; i++) {
		slots[at++] = line[i];
	}
	while (at < QP_SLOT_COUNT) {
		slots[at++] = QP_BTN_NONE;
	}

	// Whatever did not fit, which only the buttons appended above can be.
	for (int i = grid; i < line_n; i++) {
		if (line[i] < QP_BTN_COUNT) {
			hidden[hidden_n++] = line[i];
		}
	}
}

// Writes `count` names from `items` under `key`, "-" for an empty place.
static void write_list(const char *key, const uint8_t *items, int count) {
	char text[QP_LIST_SPLIT * 20];
	size_t used = 0;

	text[0] = '\0';
	for (int i = 0; i < count; i++) {
		const char *name = items[i] < QP_BTN_COUNT ? button_key[items[i]] : QP_SLOT_EMPTY_KEY;
		int wrote = snprintf(text + used, sizeof(text) - used, "%s%s", i ? "," : "", name);
		if (wrote <= 0 || (size_t)wrote >= sizeof(text) - used) {
			break;
		}
		used += (size_t)wrote;
	}
	config_set("quickpanel", key, text);
}

static void order_save(void) {
	// Up to the last button: the empty places after it are what a short list
	// reads back as anyway.
	int last = QP_SLOT_COUNT;
	while (last > 0 && slots[last - 1] >= QP_BTN_COUNT) {
		last--;
	}
	int head = last < QP_LIST_SPLIT ? last : QP_LIST_SPLIT;
	write_list("order", slots, head);
	write_list("order_more", slots + head, last - head);

	head = hidden_n < QP_LIST_SPLIT ? hidden_n : QP_LIST_SPLIT;
	write_list("hidden", hidden, head);
	write_list("hidden_more", hidden + head, hidden_n - head);

	config_set_int("quickpanel", "layout", QP_LAYOUT_VERSION);
	config_save();
}

static lv_obj_t *button_circle(quickpanel_button_t which) {
	switch (which) {
	case QP_BTN_WIFI:
		return wifi_btn;
	case QP_BTN_BLUETOOTH:
		return bt_btn;
	case QP_BTN_AIRPLAY:
		return airplay_btn;
	case QP_BTN_MSEB:
		return mseb_btn;
	case QP_BTN_EQ:
		return eq_btn;
	case QP_BTN_FADE:
		return fade_btn;
	case QP_BTN_GAIN:
		return gain_btn;
	case QP_BTN_LINEOUT:
		return lineout_btn;
	case QP_BTN_SONIXLINK:
		return sonixlink_btn;
	case QP_BTN_PEQ:
		return peq_btn;
	case QP_BTN_DLNA:
		return dlna_btn;
	case QP_BTN_SLEEP:
		return sleep_music_btn;
	case QP_BTN_WIFI_TRANSFER:
		return wifi_transfer_btn;
	case QP_BTN_GAPLESS:
		return gapless_btn;
	case QP_BTN_VOLUME_LIMIT:
		return vlimit_btn;
	case QP_BTN_DAC:
		return dac_btn;
	case QP_BTN_DAC_FILTER:
		return filter_btn;
	default:
		return NULL;
	}
}

// What the grid places: the circle's column, with its name under it.
static lv_obj_t *button_widget(quickpanel_button_t which) {
	lv_obj_t *circle = button_circle(which);
	return circle ? lv_obj_get_parent(circle) : NULL;
}

// Puts the widgets in the grid's order: the first QP_SLOT_VISIBLE into the
// card's own rows, the rest into the block the stretch uncovers. Both are
// wrapping flexes, so a child's index is its position on screen and nothing
// has to be rebuilt; a hidden child is skipped by the flex layout, so an empty
// place in the grid is simply a button the panel does not draw, and the row
// closes up behind it.
static void order_apply(void) {
	int at = 0;
	for (int i = 0; i < QP_SLOT_COUNT; i++) {
		if (slots[i] >= QP_BTN_COUNT) {
			continue;
		}
		lv_obj_t *btn = button_widget((quickpanel_button_t)slots[i]);
		if (!btn) {
			continue;
		}
		bool first = at < QP_SLOT_VISIBLE;
		lv_obj_t *home = first ? quick_row : extra_row;
		if (lv_obj_get_parent(btn) != home) {
			lv_obj_set_parent(btn, home);
		}
		lv_obj_set_hidden(btn, false);
		lv_obj_move_to_index(btn, first ? at : at - QP_SLOT_VISIBLE);
		at++;
	}
	for (int i = 0; i < hidden_n; i++) {
		lv_obj_t *btn = button_widget((quickpanel_button_t)hidden[i]);
		if (btn) {
			lv_obj_set_hidden(btn, true);
		}
	}

	// How far the card stretches: a line and the gap above it for each line of
	// the second block, the same pitch as the lines above.
	int extra = at > QP_SLOT_VISIBLE ? at - QP_SLOT_VISIBLE : 0;
	int lines = (extra + CC_BUTTONS_PER_LINE - 1) / CC_BUTTONS_PER_LINE;
	expand_full = lines * (cc_cell_h() + line_gap);

	// With a handle to show, the card is HANDLE_ROOM taller under the slider.
	if (panel) {
		card_h_base = card_h_rest + (expand_full ? HANDLE_ROOM : 0);
		lv_obj_set_hidden(expand_handle, expand_full == 0);
	}
	expand_to(0, false);
}

int quickpanel_hidden_count(void) {
	order_load();
	return hidden_n;
}

quickpanel_button_t quickpanel_hidden_at(int position) {
	order_load();
	if (position < 0 || position >= hidden_n) {
		return QP_BTN_NONE;
	}
	return (quickpanel_button_t)hidden[position];
}

// Takes `button` out of the list of the ones left out. A handful of bytes, so a
// memmove and not a data structure.
static void hidden_remove(quickpanel_button_t button) {
	for (int i = 0; i < hidden_n; i++) {
		if (hidden[i] != button) {
			continue;
		}
		memmove(&hidden[i], &hidden[i + 1], (size_t)(hidden_n - i - 1));
		hidden_n--;
		return;
	}
}

static void layout_changed(void) {
	order_save();
	order_apply();
}


int quickpanel_in_use_count(void) {
	order_load();
	int n = 0;
	for (int i = 0; i < QP_SLOT_COUNT; i++) {
		n += slots[i] < QP_BTN_COUNT;
	}
	return n;
}

quickpanel_button_t quickpanel_in_use_at(int position) {
	order_load();
	for (int i = 0; i < QP_SLOT_COUNT; i++) {
		if (slots[i] < QP_BTN_COUNT && position-- == 0) {
			return (quickpanel_button_t)slots[i];
		}
	}
	return QP_BTN_NONE;
}

// The buttons in the panel without `button`, in order and with no gaps.
static int in_use_without(quickpanel_button_t button, uint8_t *out) {
	int n = 0;
	for (int i = 0; i < QP_SLOT_COUNT; i++) {
		if (slots[i] < QP_BTN_COUNT && slots[i] != button) {
			out[n++] = slots[i];
		}
	}
	return n;
}

static void hidden_insert(quickpanel_button_t button, int position) {
	if (position < 0) {
		position = 0;
	}
	if (position > hidden_n) {
		position = hidden_n;
	}
	memmove(&hidden[position + 1], &hidden[position], (size_t)(hidden_n - position));
	hidden[position] = (uint8_t)button;
	hidden_n++;
}

void quickpanel_move_in_use(quickpanel_button_t button, int position) {
	order_load();
	if (button < 0 || button >= QP_BTN_COUNT) {
		return;
	}
	uint8_t list[QP_SLOT_COUNT + 1];
	int n = in_use_without(button, list);
	hidden_remove(button);

	if (position < 0) {
		position = 0;
	}
	if (position > n) {
		position = n;
	}
	memmove(&list[position + 1], &list[position], (size_t)(n - position));
	list[position] = (uint8_t)button;
	n++;

	// One too many: the last goes to the top of the ones left out.
	if (n > QP_SLOT_COUNT) {
		hidden_insert((quickpanel_button_t)list[--n], 0);
	}
	for (int i = 0; i < QP_SLOT_COUNT; i++) {
		slots[i] = i < n ? list[i] : QP_BTN_NONE;
	}
	layout_changed();
}

void quickpanel_move_hidden(quickpanel_button_t button, int position) {
	order_load();
	if (button < 0 || button >= QP_BTN_COUNT) {
		return;
	}
	uint8_t list[QP_SLOT_COUNT];
	int n = in_use_without(button, list);
	for (int i = 0; i < QP_SLOT_COUNT; i++) {
		slots[i] = i < n ? list[i] : QP_BTN_NONE;
	}
	hidden_remove(button);
	hidden_insert(button, position);
	layout_changed();
}

const char *quickpanel_button_tag(quickpanel_button_t button) {
	if (button < 0 || button >= QP_BTN_COUNT) {
		return "";
	}
	return button_tag[button];
}

const lv_image_dsc_t *quickpanel_button_icon(quickpanel_button_t button) {
	switch (button) {
	case QP_BTN_WIFI:
		return &icon_wifi;
	case QP_BTN_BLUETOOTH:
		return &icon_bluetooth;
	case QP_BTN_AIRPLAY:
		return &icon_airplay_quick;
	case QP_BTN_MSEB:
		return &icon_mseb;
	case QP_BTN_EQ:
		return &icon_equalizer;
	case QP_BTN_FADE:
		return &icon_fade_track;
	case QP_BTN_GAIN:
		return &icon_low_gain;
	case QP_BTN_LINEOUT:
		return &icon_lineout;
	case QP_BTN_SONIXLINK:
		return &icon_sonixlink_quick;
	case QP_BTN_PEQ:
		return &icon_peq_quick;
	case QP_BTN_DLNA:
		return &icon_dlna_quick;
	case QP_BTN_SLEEP:
		return &icon_moon_status;
	case QP_BTN_WIFI_TRANSFER:
		return &icon_wifi_transfer_quick;
	case QP_BTN_GAPLESS:
		return &icon_gapless_on_quick;
	case QP_BTN_VOLUME_LIMIT:
		return &icon_volume_limit_quick;
	case QP_BTN_DAC:
		return &icon_dac_quick;
	case QP_BTN_DAC_FILTER:
		return &icon_dac_filter_quick;
	default:
		return &icon_wifi;
	}
}

// ---------------------------------------------------------------------------
// construction
// ---------------------------------------------------------------------------

// First in line for a circle's tap and hold: a press that has become a drag of
// the card ends there, and the circle's own handlers never hear of it. The
// finger stays on a circle while the card carries both, and a circle keeps its
// press while the finger leaves it, so either would otherwise end the drag by
// toggling or by opening a page.
//
// So does one the mode the player is in has no place for, with a word about it.
static void circle_guard_cb(lv_event_t *e) {
	if (press_dragged) {
		lv_event_stop_processing(e);
		return;
	}
	bool held = lv_event_get_code(e) == LV_EVENT_LONG_PRESSED;
	if (!button_waits((quickpanel_button_t)(uintptr_t)lv_event_get_user_data(e), held)) {
		return;
	}
	lv_event_stop_processing(e);
	if (!held && long_press_consumed) {
		long_press_consumed = false; // the end of the hold that has already been answered
		return;
	}
	long_press_consumed = held;
	gui_notify_popup("quickpanel_leave_the_mode_first");
}

// The names under the circles are one size on the whole card, the largest at which
// each of them stands in two lines with its words whole: a short name written
// larger than the long one beside it reads as a mistake. One step down is as far
// as the card goes for the longest; past that a name goes down on its own.
static const lv_font_t *const NAME_STEPS[] = {&font_ui_20, &font_ui_18, &font_ui_16, &font_ui_14};
#define NAME_STEP_COUNT (sizeof(NAME_STEPS) / sizeof(NAME_STEPS[0]))
static size_t name_step;


// The name of a network or of headphones is as long as somebody made it. It is
// not followed below this step: two lines of it and dots can be read, four lines
// of the smallest letters cannot.
#define NAME_STEP_COUNT_FOREIGN 3

static void fit_button_label(lv_obj_t *label) {
	// What the card cut short earlier is put back before it is measured:
	// lv_label_get_text() gives the shortened text, which fits, and the name
	// would stay "Trans..." for good.
	lv_label_set_text(label, NULL);
	quickpanel_button_t which = (quickpanel_button_t)(uintptr_t)lv_obj_get_user_data(label);
	const char *text = lv_label_get_text(label);
	bool foreign = (which == QP_BTN_WIFI || which == QP_BTN_BLUETOOTH) && strcmp(text, tr(button_label[which])) != 0;
	size_t steps = foreign ? NAME_STEP_COUNT_FOREIGN : NAME_STEP_COUNT;
	const lv_font_t *font = fonts_fit(text, NAME_STEPS + name_step, steps - name_step, cell_w, 2);
	if (lv_obj_get_style_text_font(label, 0) != font) {
		lv_obj_set_style_text_font(label, font, 0);
	}
}

static void live_name_set(lv_obj_t *circle, int slot, const char *text) {
	if (!circle || strcmp(live_name[slot], text) == 0) {
		return; // said already: written again it would be laid out and painted again
	}
	snprintf(live_name[slot], sizeof(live_name[slot]), "%s", text);
	lv_obj_t *label = lv_obj_get_child(lv_obj_get_parent(circle), 1);
	lv_label_set_text(label, live_name[slot]);
	fit_button_label(label);
}

static void fit_button_labels(void) {
	lv_obj_t *rows[] = {quick_row, extra_row};
	for (int pass = 0; pass < 2; pass++) { // first what the longest asks for, then all of them
		name_step = pass ? name_step : 0;
		size_t longest = 0;
		for (size_t r = 0; r < sizeof(rows) / sizeof(rows[0]); r++) {
			for (uint32_t i = 0; rows[r] && i < lv_obj_get_child_count(rows[r]); i++) {
				lv_obj_t *cell = lv_obj_get_child(rows[r], (int32_t)i);
				lv_obj_t *label = lv_obj_get_child(cell, 1);
				if (!label) {
					continue;
				}
				// The size is chosen for what the circles are called, not for what
				// one of them is saying at the moment: it would change with that.
				const char *name = tr(button_label[(uintptr_t)lv_obj_get_user_data(label)]);
				if (pass) {
					fit_button_label(label);
				} else if (!lv_obj_is_hidden(cell) && fonts_fit(name, NAME_STEPS, NAME_STEP_COUNT, cell_w, 2) != NAME_STEPS[0]) {
					longest = 1;
				}
			}
		}
		name_step = pass ? name_step : longest;
	}
	if (edit_btn) {
		lv_obj_t *label = lv_obj_get_child(edit_btn, 0);
		lv_obj_set_style_text_font(label, fonts_fit(lv_label_get_text(label), NAME_STEPS, NAME_STEP_COUNT, EDIT_W - 16, 1), 0);
	}
}

// One round quick control and its name under it, in a column the grid places:
// a circle SX_CC_BTN across in SX_CC_BTN_OFF with the glyph white on it.
// Returns the circle, which callers attach their handlers to; the column is
// its parent. Presses bubble on to the card, so a drag that starts on a circle
// moves the card like a drag anywhere else.
// The prototype uses 32px glyphs inside 64px circles.
static const lv_image_dsc_t *button_glyph(const lv_image_dsc_t *glyph) {
	return sx_glyph_sized(glyph, 32);
}

static lv_obj_t *make_circle_button(lv_obj_t *parent, const lv_image_dsc_t *glyph, quickpanel_button_t which) {
	lv_obj_t *cell = lv_obj_create(parent);
	lv_obj_remove_style_all(cell);
	lv_obj_set_size(cell, cell_w, cc_cell_h());
	lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_row(cell, CC_LABEL_GAP, 0);
	lv_obj_set_scrollable(cell, false);
	lv_obj_set_event_bubble(cell, true);

	lv_obj_t *btn = lv_btn_create(cell);
	lv_obj_remove_style_all(btn);
	lv_obj_set_event_bubble(btn, true);
	lv_obj_add_event_cb(btn, circle_guard_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)which);
	lv_obj_add_event_cb(btn, circle_guard_cb, LV_EVENT_LONG_PRESSED, (void *)(uintptr_t)which);
	lv_obj_set_size(btn, SX_CC_BTN, SX_CC_BTN);
	lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
	lv_obj_add_style(btn, &sx_style_press, 0);
	// The pressed fill at once (principle 2): a step lighter.
	lv_obj_add_style(btn, &sx_style_surface, LV_STATE_PRESSED);
	// The name under it answers a tap too.
	touch_pad(btn, (cell_w - SX_CC_BTN) / 2, (cell_w - SX_CC_BTN) / 2, 8, CC_LABEL_GAP + 2 * lv_font_get_line_height(&font_ui_20));

	lv_obj_t *icon = lv_image_create(btn);
	lv_image_set_src(icon, button_glyph(glyph));
	lv_obj_add_style(icon, &sx_style_icon, 0);
	lv_obj_set_style_image_recolor_opa(icon, LV_OPA_COVER, 0);
	lv_obj_center(icon);

	lv_obj_t *label = lv_label_create(cell);
	lv_obj_set_width(label, cell_w);
	lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
	lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_font(label, &font_ui_20, 0);
	lv_obj_set_height(label, 2 * lv_font_get_line_height(&font_ui_20));
	lv_obj_add_style(label, &sx_style_text2, 0);
	lv_obj_set_style_text_opa(label, LV_OPA_COVER, 0);
	lv_label_set_text(label, tr(button_label[which]));
	lv_obj_set_user_data(label, (void *)(uintptr_t)which);

	return btn;
}

// The card is built once, and its measures belong to the text size of the moment
// it was built in. Changing that size in Settings has to grow the places and the
// card around them, or the names spill out of their places and the circles get
// bitten. The rows arrange themselves once their children are the right height,
// and order_apply re-runs the card's arithmetic on the new numbers.
static void rows_space(void) {
	lv_obj_t *rows[] = {quick_row, extra_row};
	for (size_t r = 0; r < sizeof(rows) / sizeof(rows[0]); r++) {
		lv_obj_set_style_pad_column(rows[r], col_gap, 0);
		lv_obj_set_style_pad_row(rows[r], line_gap, 0);
	}
	lv_obj_set_y(extra_row, line_gap);
	lv_obj_set_style_pad_row(panel, bright_gap, 0);
}

static void text_size_changed(void) {
	int cell_h = cc_cell_h();
	int name_h = 2 * (int)lv_font_get_line_height(&font_ui_20);
	int label_reach = CC_LABEL_GAP + name_h;
	grid_measure();
	lv_obj_t *rows[] = {quick_row, extra_row};
	for (size_t r = 0; r < sizeof(rows) / sizeof(rows[0]); r++) {
		for (uint32_t i = 0; rows[r] && i < lv_obj_get_child_count(rows[r]); i++) {
			lv_obj_t *cell = lv_obj_get_child(rows[r], i);
			lv_obj_set_size(cell, cell_w, cell_h);
			// Two lines of the full size whatever size the name is written in, or
			// the circles of one line would stand at different heights.
			lv_obj_set_size(lv_obj_get_child(cell, 1), cell_w, name_h);
			// The circle answers a tap over its name as well, and the name is a
			// different height now.
			touch_pad(lv_obj_get_child(cell, 0), (cell_w - SX_CC_BTN) / 2,
			          (cell_w - SX_CC_BTN) / 2, 8, label_reach);
		}
	}
	fit_button_labels();
	rows_space();
	int lines = QP_SLOT_VISIBLE / CC_BUTTONS_PER_LINE;
	int grid_h = lines * cell_h + (lines - 1) * line_gap;
	if (quick_row) {
		lv_obj_set_size(quick_row, grid_w(), grid_h);
		lv_obj_set_style_translate_x(quick_row, grid_pad() - CC_PAD, 0);
	}
	// The window of the buttons past the eighth stands outside the flex, where
	// the lines above it end -- so it moves with them. Left where it was, a grown
	// grid would draw the first stretched line through the last one at rest.
	if (extra_clip) {
		lv_obj_set_pos(extra_clip, grid_pad() - CC_PAD, BRIGHT_ROW_H + bright_gap + grid_h);
		lv_obj_set_width(extra_clip, grid_w());
	}
	card_h_rest = CC_RADIUS + CC_PAD + CC_BOTTOM_PAD + grid_h + bright_gap + BRIGHT_ROW_H;
	order_apply();
}

// Selected controls reverse the mini-player's ink and fill. Unselected ones
// use a quiet mix, preserving contrast for both pale and dark accents.
static void panel_set_color(lv_obj_t *obj, lv_style_prop_t prop, lv_color_t color, lv_style_selector_t selector) {
	lv_style_value_t old;
	if (lv_obj_get_local_style_prop(obj, prop, &old, selector) != LV_STYLE_RES_FOUND || !lv_color_eq(old.color, color))
		lv_obj_set_local_style_prop(obj, prop, (lv_style_value_t){.color = color}, selector);
}

//
// What waits for the mode to end is drawn faint: the glyph and the name by their
// opacity, the circle by its own mix -- blended, so large and so dark a patch comes
// out green in sixteen bits.
static void set_faint(lv_obj_t *obj, bool faint) {
	lv_opa_t opa = faint ? LV_OPA_40 : LV_OPA_COVER;
	if (obj && lv_obj_get_style_opa(obj, LV_PART_MAIN) != opa) {
		lv_obj_set_style_opa(obj, opa, 0);
	}
}

static void circle_button_set_on(lv_obj_t *btn, bool on) {
	if (!btn) {
		return;
	}
	lv_obj_t *icon = lv_obj_get_child(btn, 0);
	const sx_palette_t *p = sx_pal();
	lv_obj_t *label = lv_obj_get_child(lv_obj_get_parent(btn), 1);
	bool waits = label && button_waits((quickpanel_button_t)(uintptr_t)lv_obj_get_user_data(label), false);
	set_faint(icon, waits);
	set_faint(label, waits);
	if (label)
		panel_set_color(label, LV_STYLE_TEXT_COLOR, p->mini_ink, 0);
	panel_set_color(btn, LV_STYLE_BG_COLOR, sx_mix(on ? p->mini_action : p->mini_ink, p->mini_bg, on ? (waits ? 40 : 100) : (waits ? 7 : 16)), 0);
	panel_set_color(btn, LV_STYLE_BG_COLOR, sx_mix(on ? p->mini_action : p->mini_ink, p->mini_bg, on ? 85 : 28), LV_STATE_PRESSED);
	if (icon) {
		sx_set_recolor(icon, on ? p->mini_on_action : p->mini_ink);
	}
}

// The way to the page that arranges the buttons shows in the second half of the
// stretch, and comes with it.
static void edit_update(void) {
	if (!edit_btn) {
		return;
	}
	int shown = expand_full > 0 && !in_a_mode() ? (2 * expand_h - expand_full) * 255 / expand_full : 0;
	lv_obj_set_hidden(edit_btn, shown <= 0);
	if (shown > 0) {
		lv_obj_set_style_opa(edit_btn, (lv_opa_t)shown, 0);
	}
}

// The network the player is on and the headphones it is heard in, by name.
static void refresh_radio_names(void) {
	wifi_status_t wifi;
	wifi_get_status(&wifi);
	bool on_a_network = wifi_get_enabled() && wifi.state == WIFI_STATE_CONNECTED && wifi.ssid[0];
	live_name_set(wifi_btn, LIVE_WIFI, on_a_network ? wifi.ssid : tr("qp_label_wifi"));

	bt_device_t device;
	bool connected = bluetooth_get_enabled() && bluetooth_connected_device(&device) && device.name[0];
	live_name_set(bt_btn, LIVE_BLUETOOTH, connected ? device.name : tr("qp_label_bluetooth"));
}

// Whether that timer will actually stop the music: the switch on AND a length
// chosen. See the note over the handlers.
static bool sleep_timer_armed(sleeptimer_kind_t kind);

// Repaints every round control from the state it switches, so the panel shows
// the truth even when the setting was changed somewhere else.
static void refresh_audio_buttons(void) {
	const sx_palette_t *p = sx_pal();
	if (settings_icon)
		sx_set_recolor(settings_icon, p->mini_ink);
	if (brightness_icon)
		sx_set_recolor(brightness_icon, p->mini_ink);
	if (expand_handle && lv_obj_get_child_count(expand_handle))
		panel_set_color(lv_obj_get_child(expand_handle, 0), LV_STYLE_BG_COLOR, p->mini_ink, 0);
	// The plate is the quiet fill a circle carries when it is off, so the top of
	// the card and the lines under it belong to the same family. The travel lies
	// on that fill rather than on the card, so it is a deeper mix than the plate
	// instead of ink at a fifth over nothing: over the plate, a fifth would be
	// barely a line.
	if (bright_plate)
		panel_set_color(bright_plate, LV_STYLE_BG_COLOR, sx_mix(p->mini_ink, p->mini_bg, 16), 0);
	if (brightness_slider) {
		panel_set_color(brightness_slider, LV_STYLE_BG_COLOR, sx_mix(p->mini_ink, p->mini_bg, 42), LV_PART_MAIN);
		if (lv_obj_get_style_bg_opa(brightness_slider, LV_PART_MAIN) != LV_OPA_COVER)
			lv_obj_set_style_bg_opa(brightness_slider, LV_OPA_COVER, LV_PART_MAIN);
		panel_set_color(brightness_slider, LV_STYLE_BG_COLOR, p->mini_action, LV_PART_INDICATOR);
		panel_set_color(brightness_slider, LV_STYLE_BG_COLOR, p->mini_action, LV_PART_KNOB);
	}
	circle_button_set_on(eq_btn, eq_get_enabled());
	circle_button_set_on(mseb_btn, mseb_get_enabled());
	circle_button_set_on(wifi_btn, wifi_get_enabled());
	circle_button_set_on(bt_btn, bluetooth_get_enabled());
	circle_button_set_on(fade_btn, musicsettings_fade_enabled());
	circle_button_set_on(airplay_btn, airplay_get_enabled());
	circle_button_set_on(sonixlink_btn, sonixlink_get_enabled());
	circle_button_set_on(dlna_btn, dlna_get_enabled());
	circle_button_set_on(peq_btn, peq_get_enabled());
	circle_button_set_on(sleep_music_btn, sleep_timer_armed(SLEEPTIMER_MUSIC));
	if (sleep_music_btn) {
		char caption[96];
		int seconds = sleeptimer_remaining(SLEEPTIMER_MUSIC);
		if (sleeptimer_running(SLEEPTIMER_MUSIC))
			snprintf(caption, sizeof(caption), "%d:%02d", seconds / 60, seconds % 60);
		else if (audiobook_stop_at_chapter_end())
			snprintf(caption, sizeof(caption), "%s", tr("np_sleep_chapter"));
		else if (device_state_stop_after() != DEVICE_STATE_STOP_AFTER_NONE)
			snprintf(caption, sizeof(caption), "%s", tr(device_state_stop_after() == DEVICE_STATE_STOP_AFTER_ALBUM ? "np_sleep_end_album_short" : "np_sleep_end_short"));
		else
			snprintf(caption, sizeof(caption), "%s", tr("qp_label_sleep"));
		live_name_set(sleep_music_btn, LIVE_SLEEP, caption); // "end of the album" is longer than "Sleep"
	}
	refresh_radio_names();
	circle_button_set_on(wifi_transfer_btn, wifitransfer_get_enabled());
	circle_button_set_on(vlimit_btn, volume_limit_enabled());
	// The DAC and the filter are ways to a page and a choice, never "on".
	circle_button_set_on(dac_btn, false);
	circle_button_set_on(filter_btn, false);

	bool high = musicsettings_high_gain();
	if (gain_btn) {
		lv_obj_t *icon = lv_obj_get_child(gain_btn, 0);
		if (icon) {
			sx_set_src(icon, button_glyph(high ? &icon_high_gain : &icon_low_gain));
		}
	}
	circle_button_set_on(gain_btn, high);
	circle_button_set_on(lineout_btn, lineout_is_active());

	// The drawing changes with the state as well as the fill: the two halves
	// closed up while on, apart while off.
	bool gapless = musicsettings_gapless_enabled();
	if (gapless_btn) {
		lv_obj_t *icon = lv_obj_get_child(gapless_btn, 0);
		if (icon) {
			sx_set_src(icon, button_glyph(gapless ? &icon_gapless_on_quick : &icon_gapless_off_quick));
		}
	}
	circle_button_set_on(gapless_btn, gapless);

	set_faint(settings_icon, in_a_mode());
	edit_update();
	if (edit_btn) {
		panel_set_color(edit_btn, LV_STYLE_TEXT_COLOR, p->mini_ink, 0);
	}
}

// After a button has switched something: the circles repaint, and the page
// under the sheet is told, since it may be the very page that setting lives on
// and must not go on showing the old state. Pages that carry one of these
// settings answer LV_EVENT_REFRESH by reading it again; the rest ignore it.
static void toggled(void) {
	refresh_audio_buttons();
	lv_obj_t *page = lv_screen_active();
	if (page) {
		lv_obj_send_event(page, LV_EVENT_REFRESH, NULL);
	}
}

// Line out: the jack driven for an amplifier, at the fixed level the stock
// player uses. Switching it on is worth a word first -- the output goes to full
// scale, and a pair of headphones still in the socket would say so loudly --
// while switching it off needs none, since it only ever lowers the level back
// to the user's own.
// The level moves the instant the mode is switched, so the number in the status
// bar has to move with it. Left to the bar's own poll, the figure would lag the
// sound by up to a second.
static void lineout_applied(void) {
	refresh_audio_buttons();
	topbar_refresh_volume(get_volume_percent());
}

static void lineout_confirmed(void *user) {
	(void)user;
	lineout_set(true);
	lineout_applied();
}

static void lineout_clicked_cb(lv_event_t *e) {
	(void)e;
	if (long_press_consumed) {
		long_press_consumed = false;
		return;
	}

	if (lineout_is_active()) {
		lineout_set(false);
		lineout_applied();
		return;
	}

	// Nothing to drive: an empty socket, or sound going out over the air, where
	// the fixed level would reach the headphones as an absolute volume.
	if (bluetooth_audio_active() || headphone_jack_state() == JACK_NONE) {
		gui_notify_popup("quickpanel_line_out_needs_the_jack");
		return;
	}

	quickpanel_close(); // the dialog belongs to the page, not under the sheet
	confirm_show("quickpanel_line_out", tr("quickpanel_the_volume_will_go_to_100"), "quickpanel_activate", lineout_confirmed, NULL);
}

static void wifi_clicked_cb(lv_event_t *e) {
	(void)e;
	if (long_press_consumed) {
		long_press_consumed = false;
		return;
	}
	if (!wifi_available()) {
		return; // no radio to switch; the settings page explains why
	}
	wifi_set_enabled(!wifi_get_enabled());
	toggled();
	topbar_refresh_radios();
}

static void bt_clicked_cb(lv_event_t *e) {
	(void)e;
	if (long_press_consumed) {
		long_press_consumed = false;
		return;
	}
	if (!bluetooth_available()) {
		return;
	}
	bluetooth_set_enabled(!bluetooth_get_enabled());
	toggled();
	topbar_refresh_radios();
}

// Whether there is a network to be reachable on. The same question the pages of
// these three services ask, so the circle and the page never disagree.
static bool wifi_is_connected(void) {
	wifi_status_t status;
	wifi_get_status(&status);
	return status.state == WIFI_STATE_CONNECTED && status.ip[0] != '\0';
}

// Switching one of the network services on with no network. Says so and
// refuses, rather than lighting a circle for something nothing can reach.
//
// Switching OFF is never gated: if it is on it goes off, whatever has happened
// to the network meanwhile.
static bool network_needed(const char *why) {
	if (wifi_is_connected()) {
		return false;
	}
	gui_notify_popup(why);
	return true;
}

// The AirPlay circle switches the receiver on: from then on the player is
// merely discoverable by phones. It does not stop playback, prompt, or open
// anything. Local music stops only when a phone actually starts sending audio,
// and it is the receiving thread that stops it (play_worker in
// system/airplay.c), not this tap. Reachable is not the same as in use, and
// this matches the Wi-Fi and Bluetooth circles beside it, which also switch on
// without switching anything off.
static void airplay_clicked_cb(lv_event_t *e) {
	(void)e;
	if (long_press_consumed) {
		long_press_consumed = false;
		return;
	}

	bool want = !airplay_get_enabled();

	if (want) {
		if (!airplay_available()) {
			gui_notify_popup("airplay_unavailable");
			return;
		}
		if (network_needed("quickpanel_airplay_only_works_over_wi_fi")) {
			return;
		}
	}

	airplay_set_enabled(want);
	toggled();
}

static void mseb_clicked_cb(lv_event_t *e) {
	(void)e;
	if (long_press_consumed) {
		long_press_consumed = false;
		return; // the long press that opened the page must not also toggle
	}
	musicsettings_set_mseb_enabled(!mseb_get_enabled());
	toggled();
}

static void eq_clicked_cb(lv_event_t *e) {
	(void)e;
	if (long_press_consumed) {
		long_press_consumed = false;
		return;
	}
	musicsettings_set_eq_enabled(!eq_get_enabled());
	toggled();
}

static void fade_clicked_cb(lv_event_t *e) {
	(void)e;
	if (long_press_consumed) {
		long_press_consumed = false;
		return;
	}
	musicsettings_set_fade_enabled(!musicsettings_fade_enabled());
	toggled();
}

// SonixLink, same contract as the radios: a tap switches the server on or off,
// a hold opens its page, which is where the address and the port are. And the
// same gate as AirPlay beside it -- a server with no network to listen on is a
// lit circle that means nothing.
static void sonixlink_clicked_cb(lv_event_t *e) {
	(void)e;
	if (long_press_consumed) {
		long_press_consumed = false;
		return;
	}

	bool want = !sonixlink_get_enabled();
	// Bluetooth carries it too, for a paired phone: Wi-Fi is needed only when
	// Bluetooth is off.
	if (want && !bluetooth_get_enabled() && network_needed("sonixlink_needs_wifi_or_bluetooth")) {
		return;
	}

	sonixlink_set_enabled(want);
	toggled();
}

// ---------------------------------------------------------------------------
// One sleep control opens the shared picker; no hidden toggle gesture.
// The existing player sheet supplies presets, track/album boundaries and Undo.
static bool sleep_timer_armed(sleeptimer_kind_t kind) { return (sleeptimer_enabled(kind) && sleeptimer_minutes(kind) > 0) || device_state_stop_after() != DEVICE_STATE_STOP_AFTER_NONE || audiobook_stop_at_chapter_end(); }
static void sleep_music_clicked_cb(lv_event_t *e) {
	(void)e;
	if (long_press_consumed) {
		long_press_consumed = false;
		return;
	}
	quickpanel_close();
	player_sleep_sheet_open();
}
static void sleep_page_cb(lv_event_t *e) {
	(void)e;
	long_press_consumed = true;
	quickpanel_close();
	player_sleep_sheet_open();
}

static void open_page(lv_obj_t *screen);

// DLNA, the third of the same family: a phone pushes music at the player over
// the network, so without one there is nothing to push it from.
static void dlna_clicked_cb(lv_event_t *e) {
	(void)e;
	if (long_press_consumed) {
		long_press_consumed = false;
		return;
	}

	bool want = !dlna_get_enabled();

	if (want) {
		if (!dlna_available()) {
			gui_notify_popup("dlna_unavailable");
			return;
		}
		if (network_needed("quickpanel_dlna_only_works_over_wi_fi")) {
			return;
		}
		// The incoming track is written to the card.
		const char *root = storage_sd_root();
		if (!root || !root[0]) {
			gui_notify_popup("dlna_no_card_note");
			return;
		}
		dlna_set_root(root);
	}

	dlna_set_enabled(want);
	toggled();
}

// Wi-Fi transfer. The server lives only as long as its page is open (see
// gui/wireless/wifitransfer.h), so switching it on opens the page with the
// server starting; switching it off stops it where it is. Same network gate as
// the three above.
static void wifi_transfer_clicked_cb(lv_event_t *e) {
	(void)e;
	if (long_press_consumed) {
		long_press_consumed = false;
		return;
	}

	if (wifitransfer_get_enabled()) {
		wifitransfer_page_stop();
		toggled();
		return;
	}
	if (!wifitransfer_available()) {
		gui_notify_popup("wifitransfer_unavailable");
		return;
	}
	if (network_needed("quickpanel_wifitransfer_only_works_over_wi_fi")) {
		return;
	}

	quickpanel_close();
	bool from_player = player_sheet_is_open();
	if (from_player) {
		player_sheet_close(false);
	}
	wifitransfer_page_open_started();
	if (from_player) {
		switcher_set_player_return(wifitransfer_screen);
	}
}

// The parametric equaliser, same contract as the graphic one beside it: a tap
// switches it, a hold opens its page.
static void peq_clicked_cb(lv_event_t *e) {
	(void)e;
	if (long_press_consumed) {
		long_press_consumed = false;
		return;
	}
	peq_set_enabled(!peq_get_enabled());
	toggled();
}

// Gapless, the switch on the playback options page: a tap flips it, a hold
// opens that page. Looked up at the press, like the sleep timer's page.
static void gapless_clicked_cb(lv_event_t *e) {
	(void)e;
	if (long_press_consumed) {
		long_press_consumed = false;
		return;
	}
	musicsettings_set_gapless_enabled(!musicsettings_gapless_enabled());
	toggled();
}

static void gapless_page_cb(lv_event_t *e) {
	(void)e;
	open_page(musicsettings_playback_screen());
}

static void gain_clicked_cb(lv_event_t *e) {
	(void)e;
	if (long_press_consumed) {
		long_press_consumed = false;
		return;
	}
	musicsettings_set_high_gain(!musicsettings_high_gain());
	toggled();
}

static void open_page(lv_obj_t *screen) {
	long_press_consumed = true;
	quickpanel_close();
	if (!screen) {
		return;
	}

	// The player is a sheet on the top layer, not a page: with it up, loading a
	// screen leaves the page behind the sheet, and closing the sheet puts its
	// own opener back, taking the page away again. So the sheet goes down
	// first, and leaving the page comes back into it -- the same route the
	// player's own menu takes to the queue and the track details.
	bool from_player = player_sheet_is_open();
	if (from_player) {
		player_sheet_close(false);
	}
	if (screen == lv_screen_active()) {
		return; // already there: switching would record a step nobody took
	}
	switch_screen(screen);
	if (from_player) {
		switcher_set_player_return(screen);
	}
}

static void open_page_cb(lv_event_t *e) { open_page(lv_event_get_user_data(e)); }

static void settings_clicked_cb(lv_event_t *e) {
	(void)e;
	if (in_a_mode()) {
		gui_notify_popup("quickpanel_leave_the_mode_first");
		return;
	}
	gui_init_rest();
	open_page(settings_screen);
	long_press_consumed = false;
}

static void edit_clicked_cb(lv_event_t *e) {
	(void)e;
	if (press_dragged) {
		return;
	}
	gui_init_rest();
	open_page(ccsettings_screen);
	long_press_consumed = false;
}

// The volume limit: a tap switches the ceilings on or off, a hold opens their
// page. The level may come down under a ceiling at once, and the status bar's
// figure is the one place that says so.
static void vlimit_clicked_cb(lv_event_t *e) {
	(void)e;
	if (long_press_consumed) {
		long_press_consumed = false;
		return;
	}
	volume_limit_set_enabled(!volume_limit_enabled());
	config_save();
	topbar_refresh_volume(get_volume_percent());
	toggled();
}

static void vlimit_page_cb(lv_event_t *e) {
	(void)e;
	open_page(musicsettings_volume_limit_screen());
}

// USB DAC mode is a page that takes the whole player over (and shuts the
// control centre while it runs), so the circle is the way to it rather than a
// switch: a tap or a hold opens it.
static void dac_clicked_cb(lv_event_t *e) {
	(void)e;
	if (long_press_consumed) {
		long_press_consumed = false;
		return;
	}
	open_page(dacpage_screen);
}

// The DAC's filter is one of four, not on or off: a tap offers the four in a
// sheet, the one in force ticked; a hold opens their page, which explains them.
static void filter_picked(void *user) { musicsettings_set_dac_filter((int)(intptr_t)user); }

static void filter_clicked_cb(lv_event_t *e) {
	(void)e;
	if (long_press_consumed) {
		long_press_consumed = false;
		return;
	}
	quickpanel_close(); // the sheet belongs to the page, not under the card
	int current = musicsettings_dac_filter();
	sx_sheet_item_t items[4];
	for (int i = 0; i < 4; i++) {
		items[i] = (sx_sheet_item_t){tr(musicsettings_dac_filter_name(i)), NULL, i == current, false, filter_picked, (void *)(intptr_t)i};
	}
	sx_sheet_menu(tr("musicsettings_filters"), NULL, items, 4);
}

static void filter_page_cb(lv_event_t *e) {
	(void)e;
	open_page(musicsettings_filter_screen());
}

void quickpanel_init(gui_config_t *cfg) {
	card_w = (int)cfg->screen_width - 2 * CC_MARGIN;
	dim_screen_h = (int)cfg->screen_height;
	// Hide the upper radius behind the opaque status bar. Content and the
	// lower edge keep their positions, including during a partial pull.
	open_y = SX_STATUSBAR_H + CC_TOP_GAP - CC_RADIUS;
	grid_measure();

	veil = lv_obj_create(lv_layer_top());
	lv_obj_remove_style_all(veil);
	lv_obj_set_size(veil, lv_pct(100), lv_pct(100));
	lv_obj_set_pos(veil, 0, 0); // see anim_y_cb: it is a tap target, not a dimmer
	lv_obj_set_scrollable(veil, false);
	lv_obj_set_clickable(veil, true);
	lv_obj_set_hidden(veil, true);
	lv_obj_add_event_cb(veil, veil_clicked_cb, LV_EVENT_CLICKED, NULL);
	static const lv_event_code_t DRAG[] = {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST};
	for (size_t i = 0; i < sizeof(DRAG) / sizeof(DRAG[0]); i++) {
		lv_obj_add_event_cb(veil, panel_drag_cb, DRAG[i], NULL);
	}

	// The darkening, built before the card so that the card draws over it (see
	// dim_update). It has the whole screen and nothing of its own on it.
	dim = lv_obj_create(veil);
	lv_obj_remove_style_all(dim);
	lv_obj_set_size(dim, lv_pct(100), lv_pct(100));
	lv_obj_set_pos(dim, 0, 0);
	lv_obj_set_scrollable(dim, false);
	lv_obj_set_clickable(dim, false);
	lv_obj_add_event_cb(dim, dim_draw_cb, LV_EVENT_DRAW_MAIN, NULL);

	// One line of buttons with their names, and the card around two of them,
	// the slider and the padding.
	int line_h = cc_cell_h();
	int lines = QP_SLOT_VISIBLE / CC_BUTTONS_PER_LINE;
	int grid_h = lines * line_h + (lines - 1) * line_gap;
	card_h_rest = CC_RADIUS + CC_PAD + CC_BOTTOM_PAD + grid_h + bright_gap + BRIGHT_ROW_H;
	card_h_base = card_h_rest;

	panel = lv_obj_create(veil);
	lv_obj_remove_style_all(panel);
	lv_obj_set_size(panel, card_w, card_h_rest);
	lv_obj_set_pos(panel, CC_MARGIN, -card_h_rest - 4);
	lv_obj_add_style(panel, &sx_style_mini, 0);
	lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(panel, CC_RADIUS, 0);
	// No sx_chrome_edge here. It drew a hairline along the card's lower edge,
	// which was the only thing saying where the card ends and the page begins --
	// and it read as a line struck through the bottom of the card. The darkening
	// of the page under the card (dim_update) says the same thing now, without
	// the line.
	lv_obj_set_style_clip_corner(panel, false, 0);
	lv_obj_set_style_pad_all(panel, CC_PAD, 0);
	lv_obj_set_style_pad_top(panel, CC_PAD + CC_RADIUS, 0);
	lv_obj_set_style_pad_bottom(panel, CC_BOTTOM_PAD, 0);
	lv_obj_set_style_pad_row(panel, bright_gap, 0);
	lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_scrollable(panel, false);
	lv_obj_set_event_bubble(panel, false);
	lv_obj_set_clickable(panel, true);
	lv_obj_add_event_cb(panel, panel_drag_cb, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(panel, panel_drag_cb, LV_EVENT_PRESSING, NULL);
	lv_obj_add_event_cb(panel, panel_drag_cb, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(panel, panel_drag_cb, LV_EVENT_PRESS_LOST, NULL);

	quick_row = lv_obj_create(panel);
	lv_obj_remove_style_all(quick_row);
	lv_obj_set_size(quick_row, grid_w(), grid_h);
	lv_obj_set_style_translate_x(quick_row, grid_pad() - CC_PAD, 0);
	lv_obj_set_scrollable(quick_row, false);
	lv_obj_set_event_bubble(quick_row, true);
	lv_obj_set_flex_flow(quick_row, LV_FLEX_FLOW_ROW_WRAP);
	lv_obj_set_flex_align(quick_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

	lv_obj_t *row = quick_row;

	// The radios: a tap switches them, a hold opens their page, the same contract
	// MSEB and the equaliser use.
	wifi_btn = make_circle_button(row, &icon_wifi, QP_BTN_WIFI);
	lv_obj_add_event_cb(wifi_btn, wifi_clicked_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(wifi_btn, open_page_cb, LV_EVENT_LONG_PRESSED, wifisettings_screen);

	bt_btn = make_circle_button(row, &icon_bluetooth, QP_BTN_BLUETOOTH);
	lv_obj_add_event_cb(bt_btn, bt_clicked_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(bt_btn, open_page_cb, LV_EVENT_LONG_PRESSED, btsettings_screen);

	// AirPlay sits beside the other two radios because it is a switch to reach
	// while doing something else, not a page to enter. Same contract as Wi-Fi and
	// Bluetooth: tap switches it, long press opens the page, which remains where
	// the incoming stream is shown.
	airplay_btn = make_circle_button(row, &icon_airplay_quick, QP_BTN_AIRPLAY);
	lv_obj_add_event_cb(airplay_btn, airplay_clicked_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(airplay_btn, open_page_cb, LV_EVENT_LONG_PRESSED, airplay_screen);

	// MSEB and the equaliser: tap to switch on or off, hold to open the page.
	mseb_btn = make_circle_button(row, &icon_mseb, QP_BTN_MSEB);
	lv_obj_add_event_cb(mseb_btn, mseb_clicked_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(mseb_btn, open_page_cb, LV_EVENT_LONG_PRESSED, musicsettings_mseb_screen());

	eq_btn = make_circle_button(row, &icon_equalizer, QP_BTN_EQ);
	lv_obj_add_event_cb(eq_btn, eq_clicked_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(eq_btn, open_page_cb, LV_EVENT_LONG_PRESSED, musicsettings_eq_screen());

	// Crossfade, same contract: tap switches it, hold opens its page.
	fade_btn = make_circle_button(row, &icon_fade_track, QP_BTN_FADE);
	lv_obj_add_event_cb(fade_btn, fade_clicked_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(fade_btn, open_page_cb, LV_EVENT_LONG_PRESSED, musicsettings_fade_screen());

	// Gain is the odd control: two states rather than on and off, so the glyph
	// itself changes and the accent marks only the loud one. Low gain is not
	// "off", it is the normal setting. No long press: gain is a plain switch on
	// the music settings page rather than a section of its own.
	gain_btn = make_circle_button(row, &icon_low_gain, QP_BTN_GAIN);
	lv_obj_add_event_cb(gain_btn, gain_clicked_cb, LV_EVENT_CLICKED, NULL);

	// Line out: a tap switches the jack between headphones and an amplifier. No
	// long press either -- there is no page behind it.
	lineout_btn = make_circle_button(row, &icon_lineout, QP_BTN_LINEOUT);
	lv_obj_add_event_cb(lineout_btn, lineout_clicked_cb, LV_EVENT_CLICKED, NULL);

	sonixlink_btn = make_circle_button(row, &icon_sonixlink_quick, QP_BTN_SONIXLINK);
	lv_obj_add_event_cb(sonixlink_btn, sonixlink_clicked_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(sonixlink_btn, open_page_cb, LV_EVENT_LONG_PRESSED, sonixlink_screen);

	peq_btn = make_circle_button(row, &icon_peq_quick, QP_BTN_PEQ);
	lv_obj_add_event_cb(peq_btn, peq_clicked_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(peq_btn, open_page_cb, LV_EVENT_LONG_PRESSED, peqpage_screen());

	dlna_btn = make_circle_button(row, &icon_dlna_quick, QP_BTN_DLNA);
	lv_obj_add_event_cb(dlna_btn, dlna_clicked_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(dlna_btn, open_page_cb, LV_EVENT_LONG_PRESSED, dlna_screen);

	sleep_music_btn = make_circle_button(row, &icon_moon_status, QP_BTN_SLEEP);
	lv_obj_add_event_cb(sleep_music_btn, sleep_music_clicked_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(sleep_music_btn, sleep_page_cb, LV_EVENT_LONG_PRESSED, NULL);

	// A tap opens the page with the server starting; a hold opens it as it is.
	wifi_transfer_btn = make_circle_button(row, &icon_wifi_transfer_quick, QP_BTN_WIFI_TRANSFER);
	lv_obj_add_event_cb(wifi_transfer_btn, wifi_transfer_clicked_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(wifi_transfer_btn, open_page_cb, LV_EVENT_LONG_PRESSED, wifitransfer_screen);

	gapless_btn = make_circle_button(row, &icon_gapless_off_quick, QP_BTN_GAPLESS);
	lv_obj_add_event_cb(gapless_btn, gapless_clicked_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(gapless_btn, gapless_page_cb, LV_EVENT_LONG_PRESSED, NULL);

	vlimit_btn = make_circle_button(row, &icon_volume_limit_quick, QP_BTN_VOLUME_LIMIT);
	lv_obj_add_event_cb(vlimit_btn, vlimit_clicked_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(vlimit_btn, vlimit_page_cb, LV_EVENT_LONG_PRESSED, NULL);

	dac_btn = make_circle_button(row, &icon_dac_quick, QP_BTN_DAC);
	lv_obj_add_event_cb(dac_btn, dac_clicked_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(dac_btn, open_page_cb, LV_EVENT_LONG_PRESSED, dacpage_screen);

	filter_btn = make_circle_button(row, &icon_dac_filter_quick, QP_BTN_DAC_FILTER);
	lv_obj_add_event_cb(filter_btn, filter_clicked_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(filter_btn, filter_page_cb, LV_EVENT_LONG_PRESSED, NULL);

	// Brightness: the sun and the travel together on one plate -- as tall as the
	// pills elsewhere on the player and with its corners pulled in as far as they
	// go, so the control reads as one thing to grab rather than a glyph and a
	// loose line. The plate takes the width the gear leaves over and the travel
	// what is left inside it; the gear stands outside the plate on the card
	// itself, so the two never lie on top of each other. No knob, as on the
	// prototype: the fill's end is where the finger is. Built after the grid and
	// put in front of it below, so the card reads: brightness, then the buttons.
	bright_row = lv_obj_create(panel);
	lv_obj_remove_style_all(bright_row);
	lv_obj_set_size(bright_row, lv_pct(100), BRIGHT_ROW_H);
	lv_obj_set_style_pad_right(bright_row, 10, 0);
	lv_obj_set_style_pad_column(bright_row, 18, 0);
	// Where the plate starts. The line's whole width is spoken for -- the gear is
	// where the plate leaves it -- so padding here moves the plate's left edge and
	// takes the same room off the plate: the gear keeps its place to the pixel.
	lv_obj_set_style_pad_left(bright_row, BRIGHT_PLATE_OFF, 0);
	lv_obj_set_scrollable(bright_row, false);
	lv_obj_set_event_bubble(bright_row, true);
	lv_obj_set_flex_flow(bright_row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(bright_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

	bright_plate = lv_obj_create(bright_row);
	lv_obj_remove_style_all(bright_plate);
	lv_obj_set_height(bright_plate, BRIGHT_PLATE_H);
	lv_obj_set_flex_grow(bright_plate, 1);
	lv_obj_set_style_radius(bright_plate, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_opa(bright_plate, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_color(bright_plate, sx_mix(sx_pal()->mini_ink, sx_pal()->mini_bg, 16), 0);
	lv_obj_set_style_pad_left(bright_plate, BRIGHT_PLATE_PAD_L, 0);
	lv_obj_set_style_pad_right(bright_plate, BRIGHT_PLATE_PAD_R, 0);
	lv_obj_set_style_pad_column(bright_plate, BRIGHT_PLATE_GAP, 0);
	lv_obj_set_scrollable(bright_plate, false);
	// Not a target of its own: the plate is the ground under the travel, and a
	// press anywhere on it either belongs to the slider -- whose reach covers the
	// plate -- or is the card being dragged.
	lv_obj_set_clickable(bright_plate, false);
	lv_obj_set_flex_flow(bright_plate, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(bright_plate, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

	brightness_icon = lv_image_create(bright_plate);
	lv_image_set_src(brightness_icon, &icon_sun);
	lv_obj_add_style(brightness_icon, &sx_style_icon2, 0);
	lv_obj_set_style_image_recolor_opa(brightness_icon, LV_OPA_COVER, 0);

	brightness_slider = lv_slider_create(bright_plate);
	lv_obj_set_height(brightness_slider, BRIGHT_TRACK_H);
	lv_obj_set_flex_grow(brightness_slider, 1);
	lv_slider_set_range(brightness_slider, 1, 100);
	lv_obj_set_style_radius(brightness_slider, LV_RADIUS_CIRCLE, LV_PART_MAIN);
	lv_obj_add_style(brightness_slider, &sx_style_press, LV_PART_MAIN);
	lv_obj_set_style_bg_opa(brightness_slider, LV_OPA_COVER, LV_PART_MAIN);
	lv_obj_set_style_bg_color(brightness_slider, sx_mix(sx_pal()->mini_ink, sx_pal()->mini_bg, 42), LV_PART_MAIN);
	lv_obj_set_style_radius(brightness_slider, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
	lv_obj_set_style_bg_color(brightness_slider, sx_pal()->mini_action, LV_PART_INDICATOR);
	lv_obj_set_style_bg_color(brightness_slider, sx_pal()->mini_action, LV_PART_KNOB);
	lv_obj_set_style_bg_opa(brightness_slider, LV_OPA_COVER, LV_PART_KNOB);
	lv_obj_set_style_radius(brightness_slider, LV_RADIUS_CIRCLE, LV_PART_KNOB);
	lv_obj_set_style_shadow_width(brightness_slider, 0, LV_PART_KNOB);
	lv_obj_set_style_outline_width(brightness_slider, 0, LV_PART_KNOB);
	lv_obj_set_style_border_width(brightness_slider, 0, LV_PART_KNOB);
	// The disc at the fill's end, the player's own size: the travel ends on the
	// middle of the plate's right end, so that is where the disc comes to rest at
	// the top of its range.
	lv_obj_set_style_pad_all(brightness_slider, BRIGHT_KNOB_PAD, LV_PART_KNOB);
	// The whole row high, so a finger anywhere on the line takes it -- the plate
	// and the sun included. Where its reach and the gear's overlap the gear wins:
	// it is built after the plate, and the topmost object is the one found.
	lv_obj_set_ext_click_area(brightness_slider, (BRIGHT_ROW_H - BRIGHT_TRACK_H) / 2);
	lv_obj_add_event_cb(brightness_slider, brightness_changed_cb, LV_EVENT_VALUE_CHANGED, NULL);
	lv_obj_add_event_cb(brightness_slider, brightness_released_cb, LV_EVENT_RELEASED, NULL);

	// A permanent Settings entry, independent of the configurable toggles.
	lv_obj_t *settings_button = lv_button_create(bright_row);
	lv_obj_remove_style_all(settings_button);
	lv_obj_set_size(settings_button, 48, BRIGHT_ROW_H);
	lv_obj_set_style_radius(settings_button, SX_CARD_R, 0);
	lv_obj_add_style(settings_button, &sx_style_press, LV_STATE_PRESSED);
	lv_obj_set_scrollable(settings_button, false);
	lv_obj_add_event_cb(settings_button, settings_clicked_cb, LV_EVENT_CLICKED, NULL);
	settings_icon = lv_image_create(settings_button);
	lv_image_set_src(settings_icon, sx_glyph_sized(&icon_music_settings, 28));
	lv_obj_set_style_image_recolor_opa(settings_icon, LV_OPA_COVER, 0);
	lv_obj_center(settings_icon);
	lv_obj_set_clickable(settings_icon, false);

	// Up to the top of the card. The card lays its children out in the order they
	// were built, and the slider is built last of the two because its row wants
	// the accent the grid is built with; this is where the order says otherwise.
	// The grid and the stretch below it measure themselves from where they stand,
	// so nothing else has to know the slider moved.
	lv_obj_move_to_index(bright_row, 0);

	// The buttons past the eighth. A window outside the flex, starting where the
	// first two lines end -- below the slider, which is no longer between the
	// lines and the window -- opens as tall as the stretch; the buttons sit in it
	// one gap down, so they read as further lines of the grid above. The window
	// clips them, so the stretch is what uncovers them.
	extra_clip = lv_obj_create(panel);
	lv_obj_remove_style_all(extra_clip);
	lv_obj_set_ignore_layout(extra_clip, true);
	lv_obj_set_size(extra_clip, grid_w(), 0);
	lv_obj_set_pos(extra_clip, grid_pad() - CC_PAD, BRIGHT_ROW_H + bright_gap + grid_h);
	lv_obj_set_scrollable(extra_clip, false);
	lv_obj_set_event_bubble(extra_clip, true);
	lv_obj_set_hidden(extra_clip, true);

	extra_row = lv_obj_create(extra_clip);
	lv_obj_remove_style_all(extra_row);
	lv_obj_set_size(extra_row, lv_pct(100), LV_SIZE_CONTENT);
	rows_space();
	lv_obj_set_scrollable(extra_row, false);
	lv_obj_set_event_bubble(extra_row, true);
	lv_obj_set_flex_flow(extra_row, LV_FLEX_FLOW_ROW_WRAP);
	lv_obj_set_flex_align(extra_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

	// The way to the page that arranges the buttons, on the handle's line: there
	// it takes no room from the buttons, which at the largest text have none to
	// give.
	edit_btn = lv_button_create(panel);
	lv_obj_remove_style_all(edit_btn);
	lv_obj_set_ignore_layout(edit_btn, true);
	lv_obj_set_size(edit_btn, EDIT_W, HANDLE_ROOM + CC_PAD);
	lv_obj_align(edit_btn, LV_ALIGN_BOTTOM_RIGHT, 0, CC_BOTTOM_PAD);
	lv_obj_add_style(edit_btn, &sx_style_press, LV_STATE_PRESSED);
	lv_obj_set_style_radius(edit_btn, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_event_bubble(edit_btn, true);
	lv_obj_add_event_cb(edit_btn, edit_clicked_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t *edit_label = lv_label_create(edit_btn);
	lv_label_set_text(edit_label, tr("quickpanel_edit"));
	lv_obj_center(edit_label);
	lv_obj_set_hidden(edit_btn, true);

	// The handle: a short line in the band under the grid -- the room the
	// card gains for it and the card's bottom padding -- which travels down
	// with the edge as the card stretches. The line is what is seen; the strip
	// round it is what a tap finds, and a tap folds or stretches the card.
	expand_handle = lv_obj_create(panel);
	lv_obj_remove_style_all(expand_handle);
	lv_obj_set_ignore_layout(expand_handle, true);
	lv_obj_set_size(expand_handle, HANDLE_W, HANDLE_ROOM + CC_PAD);
	lv_obj_align(expand_handle, LV_ALIGN_BOTTOM_MID, 0, CC_BOTTOM_PAD);
	lv_obj_set_scrollable(expand_handle, false);
	lv_obj_set_event_bubble(expand_handle, true);
	lv_obj_set_clickable(expand_handle, true);
	lv_obj_add_event_cb(expand_handle, expand_handle_clicked_cb, LV_EVENT_CLICKED, NULL);

	lv_obj_t *pill = lv_obj_create(expand_handle);
	lv_obj_remove_style_all(pill);
	lv_obj_set_size(pill, SX_SHEET_HANDLE_W, SX_SHEET_HANDLE_H);
	lv_obj_center(pill);
	lv_obj_set_style_radius(pill, LV_RADIUS_CIRCLE, 0);
	lv_obj_add_style(pill, &sx_style_hairline, 0);
	lv_obj_set_style_bg_opa(pill, LV_OPA_40, 0);
	lv_obj_set_clickable(pill, false);

	// Built in the order above, then arranged into the user's -- see
	// Settings > More > Control centre. Last, once both rows and the handle
	// exist to arrange.
	order_load();
	order_apply();
	fit_button_labels();
	theme_register_refresh(refresh_audio_buttons);
	fonts_register_change(text_size_changed);

	poll_timer = lv_timer_create(poll_cb, PANEL_POLL_MS, NULL);
	lv_timer_pause(poll_timer);
}
