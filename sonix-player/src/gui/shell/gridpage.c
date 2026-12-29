#include "sx_frame.h"
#include "gridpage.h"
#include "main_menu.h"

#include <stdlib.h>
#include <string.h>

#include "lvgl/lvgl.h"

#include "src/gui/nowplaying/coverflow.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/sx_card.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/sx_styles.h"
#include "src/gui/shell/sx_tokens.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/config.h"
#include "src/system/core/lang.h"
#include "src/system/device/usb.h"

// 2.0 tiles (sx_tokens.h): 12 px apart, 20 px corners, and a height worked
// out from the room there is, the mini player's slot included, kept between
// SX_TILE_H_MIN and the page's maximum.
#define GRID_GAP SX_TILE_GAP
#define TILE_RADIUS SX_TILE_R

// A tile's glyph is drawn at the size it was authored: the tile variants in
// icons.c are rendered from the SVGs at that size (see TILE_ICON_PX), so nothing
// here resamples them.

// Whether the finger is holding a tile. This fork sends CLICKED on release even
// after LONG_PRESSED, so the hold that opened a popup would otherwise also open
// the section the tile leads to. The next press clears the word, wherever on the
// grid it lands; a swipe never sets it, since a moved finger is not a hold.
static bool tile_held;

static void tile_pressed_cb(lv_event_t *e) {
	(void)e;
	tile_held = false;
}

static void tile_hold_cb(lv_event_t *e) {
	tile_held = true;
	void (*hold)(void) = (void (*)(void))lv_event_get_user_data(e);
	if (hold) {
		hold();
	}
}

// A page answering a hold with a control of its own, rather than through the
// entry's `hold` field, gives the grid the same word: this LVGL sends the tap on
// the way out of a hold too, and the tile must not open its section as well.
void gridpage_hold_answered(void) {
	tile_held = true;
}

static void unavailable_cb(lv_event_t *e) {
	if (tile_held) {
		return; // the tile was held, and answered that instead
	}
	if (player_sheet_drag_active() || switcher_back_drag_active() || coverflow_drag_active() || main_menu_edit_active()) {
		return; // this was a swipe across the tile, not a tap on it
	}

	const char *label = lv_event_get_user_data(e);
	char message[160];

	// tr() on the way in as well: what is stored on the tile is the tag, and
	// the message has to name the tile the way the tile does.
	lv_snprintf(message, sizeof(message), tr("grid_not_yet_available"), tr(label));
	gui_notify_popup(message);
}

static void action_cb(lv_event_t *e) {
	if (tile_held) {
		return; // the tile was held, and answered that instead
	}
	if (player_sheet_drag_active() || switcher_back_drag_active() || coverflow_drag_active() || main_menu_edit_active()) {
		return; // a swipe, not a tap
	}

	void (*action)(void) = (void (*)(void))lv_event_get_user_data(e);
	action();
}

static void target_cb(lv_event_t *e) {
	if (tile_held)
		return; // the tile was held, and answered that instead
	if (player_sheet_drag_active() || switcher_back_drag_active() || coverflow_drag_active() || main_menu_edit_active())
		return;
	// Provider pages are created lazily, after Home has already been drawn.
	// Resolve the screen after construction rather than capturing a null root.
	gui_init_rest();
	lv_obj_t **target = lv_event_get_user_data(e);
	if (target && *target)
		switch_screen(*target);
}

// The two children add_tile() puts on every tile, in the order it makes them.
#define TILE_ICON_CHILD 0
#define TILE_LABEL_CHILD 1
#define TILE_SUBTITLE_CHILD 2

// The dots of a caption too long for its tile. LVGL cuts what does not fit
// anywhere: it keeps letters until the row is full, and a word pays for the
// whole phrase -- «файловый менеджер» ends as «файловы…», one word broken
// for the other. The tile lays a caption over its lines word by word instead:
// a word that fits its line is left whole and moves to the line under when
// the current one is full, and only the word that runs out of the caption's
// last line gives up its tail to the dots. A caption whose words all fit --
// every size the pages were measured for -- comes back untouched, byte for
// byte, and those pages draw exactly as before.
#define TILE_TEXT_DOTS "..."
#define TILE_TEXT_MAX 192

// UTF-8 walked by hand: this LVGL keeps its own walker out of the public
// headers, and a caption is a short string measured in bytes this way.
static size_t tile_text_char_bytes(unsigned char lead) {
	if ((lead & 0x80) == 0) {
		return 1;
	}
	if ((lead & 0xE0) == 0xC0) {
		return 2;
	}
	if ((lead & 0xF0) == 0xE0) {
		return 3;
	}
	if ((lead & 0xF8) == 0xF0) {
		return 4;
	}
	return 1; // not a lead byte: one byte and on
}

// The width of `bytes` bytes of text in `font`, on one unbroken line.
static int tile_text_word_width(const char *word, size_t bytes, const lv_font_t *font) {
	char probe[TILE_TEXT_MAX];
	if (bytes >= sizeof(probe)) {
		bytes = sizeof(probe) - 1;
	}
	memcpy(probe, word, bytes);
	probe[bytes] = '\0';
	lv_point_t size;
	lv_text_get_size(&size, probe, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
	return size.x;
}

// Step `write` back over one character of the line it has been building.
static void tile_text_back(char **write, const char *lowest) {
	(*write)--;
	while (*write > lowest && ((unsigned char) **write & 0xC0) == 0x80) {
		(*write)--;
	}
}

static const char *tile_text_fit(const char *text, const lv_font_t *font, int width, int max_lines) {
	static char out[TILE_TEXT_MAX];
	if (!text || !font || width <= 0 || max_lines < 1) {
		return text;
	}
	int dot_w = 0;
	for (const char *d = TILE_TEXT_DOTS; *d; d++) {
		dot_w += lv_font_get_glyph_width(font, (uint32_t)*d, 0);
	}
	// The space is asked of the glyph itself: a lone " " measured through
	// lv_text_get_size comes back empty, that call counts a line's text and
	// lets a trailing space go -- and a caption glued word to word is what
	// came of it once.
	int space_w = lv_font_get_glyph_width(font, ' ', 0);
	char *write = out;
	char *const end = out + sizeof(out) - 1;
	const char *line_start = out; // the caption's current line, in `out`
	int line_w = 0;               // its width so far
	int lines = 1;
	const char *p = text;
	while (*p) {
		while (*p == ' ') {
			p++;
		}
		if (!*p) {
			break;
		}
		const char *word = p;
		while (*p && *p != ' ') {
			p += tile_text_char_bytes((unsigned char)*p);
		}
		size_t bytes = (size_t)(p - word);
		int word_w = tile_text_word_width(word, bytes, font);
		int sep = line_w > 0 ? space_w : 0;
		if (line_w + sep + word_w <= width) {
			if (bytes > (size_t)(end - write)) {
				break; // the buffer is done; what stands is still a caption
			}
			if (line_w > 0) {
				*write++ = ' ';
			}
			memcpy(write, word, bytes);
			write += bytes;
			line_w += sep + word_w;
			continue;
		}
		// The word does not fit where it stands.
		if (lines < max_lines && line_w > 0) {
			// There is a line under it: the whole word moves down, which the
			// reader takes as the caption growing, not as a word broken in
			// two -- the one thing the phrase dots did wrong.
			if (write == end) {
				break;
			}
			*write++ = '\n';
			lines++;
			line_start = write;
			line_w = 0;
			sep = 0;
			if (word_w <= width) {
				if (bytes > (size_t)(end - write)) {
					break;
				}
				memcpy(write, word, bytes);
				write += bytes;
				line_w = word_w;
				continue;
			}
			// Even alone on a line the word is too long for the tile: it
			// falls through to the dots below and keeps its own head.
		}
		// This is the caption's last line. What stands of the word stands
		// with the dots after it, and nothing stands past the dots.
		if (line_w > 0 && sep + dot_w + tile_text_word_width(word, 1, font) > width) {
			// Not even the word's first letter fits beside the dots: the
			// word goes whole, and the dots take its place.
			while (write > line_start && *(write - 1) == ' ') {
				write--;
			}
			line_w = tile_text_word_width(line_start, (size_t)(write - line_start), font);
		} else {
			while (bytes > 0 &&
				   line_w + sep + tile_text_word_width(word, bytes, font) + dot_w > width) {
				bytes--;
				while (bytes > 0 && ((unsigned char)word[bytes] & 0xC0) == 0x80) {
					bytes--;
				}
			}
			if (bytes > 0) {
				if (line_w > 0 && write < end) {
					*write++ = ' ';
					line_w += sep;
				}
				if (bytes > (size_t)(end - write)) {
					bytes = (size_t)(end - write);
				}
				memcpy(write, word, bytes);
				write += bytes;
				line_w += tile_text_word_width(word, bytes, font);
			} else if (write > line_start && *(write - 1) == ' ') {
				write--;
			}
		}
		// The dots have to fit the line too: peel the tail, and any space,
		// until they do.
		while (write > line_start && line_w + dot_w > width) {
			tile_text_back(&write, line_start);
			line_w = tile_text_word_width(line_start, (size_t)(write - line_start), font);
		}
		for (const char *d = TILE_TEXT_DOTS; *d && write < end; d++) {
			*write++ = *d;
		}
		break; // the caption ended in dots: the rest of it is gone
	}
	*write = '\0';
	return strcmp(out, text) != 0 ? out : text;
}

// A tile caption keeps its tag here, so the cut above can be redone when the
// text size or the language changes with the page still open: the cut is measured
// in the font of the moment, and the old one would be kept for another font. The
// tag and not the words, or the tile would go on in the language it was made in.
typedef struct tile_text {
	char *tag;
	const lv_font_t *fitted_font;
	int fitted_width;
	// In the middle of the tile a name of one line stands between the two a
	// longer one takes, so the block under the glyph keeps its centre.
	bool centred;
	// On a tile's line of metadata this is the page's filler, kept where
	// refresh_subtitles() expects it; NULL on the name label.
	void (*fill)(char *, size_t);
} tile_text_t;

static void tile_text_set(lv_obj_t *label, tile_text_t *src, const char *tag);
static tile_text_t *tile_text_attach(lv_obj_t *label);

// A tile is as wide as it is, and the text on it is three sizes in twelve
// languages. What does not fit at its own size is written a step smaller, two at
// the most, and ends in dots only after that: a name a little smaller than its
// neighbour's says more than half a name.
static const lv_font_t *const NAME_FONTS[] = {&font_ui_24_bold, &font_ui_22_bold, &font_ui_20_bold};
static const lv_font_t *const SUBTITLE_FONTS[] = {&font_ui_20, &font_ui_18, &font_ui_16};
#define TILE_FONT_STEPS 3

static void tile_text_apply(lv_obj_t *label, tile_text_t *src) {
	int width = lv_obj_get_width(label);
	// How many lines the label was given, in the font its box was made for: the
	// caption is laid out over them, whole word by whole word.
	int line_h = lv_font_get_line_height(NAME_FONTS[0]);
	int max_lines = line_h > 0 ? lv_obj_get_height(label) / line_h : 1;
	if (max_lines < 1) {
		max_lines = 1;
	}
	const lv_font_t *font = NAME_FONTS[0];
	const char *whole = tr(src->tag);
	const char *fitted = tile_text_fit(whole, font, width, max_lines);
	for (int i = 1; i < TILE_FONT_STEPS && strstr(fitted, TILE_TEXT_DOTS) && !strstr(whole, TILE_TEXT_DOTS); i++) {
		font = NAME_FONTS[i];
		fitted = tile_text_fit(whole, font, width, max_lines);
	}
	src->fitted_font = font; // before the style is set: its event comes back here
	src->fitted_width = width;
	if (strcmp(fitted, lv_label_get_text(label)) != 0) {
		lv_label_set_text(label, fitted);
	}
	int drop = line_h - lv_font_get_line_height(font); // on the line of the others all the same
	if (src->centred && max_lines > 1 && !strchr(fitted, '\n')) {
		drop += line_h / 2;
	}
	if (lv_obj_get_style_text_font(label, 0) != font) {
		lv_obj_set_style_text_font(label, font, 0);
	}
	if (lv_obj_get_style_pad_top(label, 0) != drop) {
		lv_obj_set_style_pad_top(label, drop, 0);
	}
}

// The line under the name, asked of its section again.
static void tile_subtitle_fill(lv_obj_t *sub, int width) {
	void (*fill)(char *, size_t) = (void (*)(char *, size_t))lv_obj_get_user_data(sub);
	char text[96] = "";
	if (fill) {
		fill(text, sizeof(text));
	}
	const lv_font_t *font = SUBTITLE_FONTS[0];
	for (int i = 0; i < TILE_FONT_STEPS; i++) {
		lv_point_t size;
		font = SUBTITLE_FONTS[i];
		lv_text_get_size(&size, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
		if (size.x <= width) {
			break;
		}
	}
	if (lv_obj_get_style_text_font(sub, 0) != font) {
		lv_obj_set_style_text_font(sub, font, 0);
	}
	int drop = lv_font_get_line_height(SUBTITLE_FONTS[0]) - lv_font_get_line_height(font);
	if (lv_obj_get_style_pad_top(sub, 0) != drop) {
		lv_obj_set_style_pad_top(sub, drop, 0);
	}
	sx_set_text(sub, text);
}

static void tile_text_event_cb(lv_event_t *e) {
	lv_obj_t *label = (lv_obj_t *)lv_event_get_target(e);
	tile_text_t *src = (tile_text_t *)lv_obj_get_user_data(label);
	if (!src || !src->tag) {
		return;
	}
	if (lv_event_get_code(e) == LV_EVENT_DELETE) {
		free(src->tag);
		src->tag = NULL;
		lv_obj_set_user_data(label, NULL);
		free(src);
		return;
	}
	if (lv_obj_get_style_text_font(label, 0) != src->fitted_font ||
	    lv_obj_get_width(label) != src->fitted_width) {
		tile_text_apply(label, src);
	}
}

static void tile_text_set(lv_obj_t *label, tile_text_t *src, const char *tag) {
	if (!src) {
		lv_label_set_text(label, tr(tag));
		return;
	}
	if (!tag) {
		tag = "";
	}
	if (!src->tag || strcmp(src->tag, tag) != 0) {
		free(src->tag);
		src->tag = strdup(tag);
	}
	if (!src->tag) {
		lv_label_set_text(label, tr(tag));
		return;
	}
	src->fitted_font = NULL;
	src->fitted_width = -1;
	tile_text_apply(label, src);
}

static tile_text_t *tile_text_attach(lv_obj_t *label) {
	tile_text_t *src = calloc(1, sizeof(*src));
	if (!src) {
		return NULL;
	}
	lv_obj_set_user_data(label, src);
	lv_obj_add_event_cb(label, tile_text_event_cb, LV_EVENT_DELETE, NULL);
	lv_obj_add_event_cb(label, tile_text_event_cb, LV_EVENT_STYLE_CHANGED, NULL);
	// The width of an ignored-layout child is only known after the tile's own
	// layout pass; the cut is remeasured when it arrives, and again whenever
	// the text size changes the font under the caption.
	lv_obj_add_event_cb(label, tile_text_event_cb, LV_EVENT_SIZE_CHANGED, NULL);
	return src;
}

// The tile measured its slots around the font of the day: where the caption
// sits, how tall its lines are, and how tall the line of metadata under it.
// Switching the text size with the page open changes the font under the tile
// and nothing else, so the caption went on hanging at the height the old font
// was drawn at until the page was built again. The tile writes its
// measurements down here and works them out again on every switch, which is
// what fonts_register_change() exists for.
typedef struct tile_layout {
	struct tile_layout *next;
	lv_obj_t *tile;
	lv_obj_t *icon;
	lv_obj_t *label;
	lv_obj_t *subtitle;
	const lv_image_dsc_t *glyph; // as the page names it: the big one, where there are two
	bool (*active)(void);
	int width, height; // the tile's own, at its full size
	int scale;         // what of that size its words are laid out for, in 256ths
	// Whether the band under the name belongs to the caption (a tile without
	// metadata) or to the line of metadata.
	bool caption_band;
} tile_layout_t;

static tile_layout_t *tile_layouts;

// The tile at `scale` (gridpage_set_scale()).
static int tile_across(const tile_layout_t *lay, int scale) { return lay->width * (256 + scale) / 512; }
static int tile_down(const tile_layout_t *lay, int scale) { return lay->height * scale / 256; }

static int look = -1; // read when the first tile is made

grid_look_t gridpage_look(void) {
	if (look < 0) {
		look = config_get_int("ui", "tiles_look", GRID_LOOK_EXTENDED) == GRID_LOOK_MINIMAL ? GRID_LOOK_MINIMAL : GRID_LOOK_EXTENDED;
	}
	return (grid_look_t)look;
}

static bool tile_plated(const tile_layout_t *lay) { return lay->active || gridpage_look() == GRID_LOOK_EXTENDED; }

// The glyph large in the middle, the name under it. Two lines for the name on
// every tile, so the glyphs of a page stand level whatever is written there.
#define CENTRED_GLYPH 58
#define CENTRED_INSET 12

static void tile_measure_centred(tile_layout_t *lay) {
	int line_h = lv_font_get_line_height(&font_ui_24_bold);
	int glyph = LV_MAX((int)lay->glyph->header.h, CENTRED_GLYPH);
	int air = (tile_down(lay, lay->scale) - glyph - 2 * line_h) / 3; // over the glyph, under it, under the name
	lv_image_set_src(lay->icon, lay->glyph);
	lv_obj_remove_style(lay->icon, &sx_style_panel_plate, 0);
	lv_obj_set_style_radius(lay->icon, 0, 0);
	lv_obj_set_size(lay->icon, glyph, glyph);
	lv_obj_align(lay->icon, LV_ALIGN_TOP_MID, 0, air + air / 3);
	lv_obj_set_style_text_align(lay->label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_size(lay->label, tile_across(lay, lay->scale) - 2 * CENTRED_INSET, 2 * line_h);
	lv_label_set_max_lines(lay->label, 0);
	lv_obj_align(lay->label, LV_ALIGN_BOTTOM_MID, 0, -(air - air / 3));
	lv_obj_set_hidden(lay->subtitle, true);
}

static void tile_measure_plated(tile_layout_t *lay) {
	int line_h = lv_font_get_line_height(&font_ui_24_bold);
	int side = (lay->height >= SX_TILE_H_R1 ? SX_TILE_PLATE : SX_TILE_PLATE_R3) * lay->scale / 256;
	// The larger sizes have the tile's margin to grow into.
	const int inset = (fonts_large_text() ? SX_TILE_INSET_LARGE : SX_TILE_INSET) * lay->scale / 256;
	int width = tile_across(lay, lay->scale) - 2 * inset;
	lv_image_set_src(lay->icon, sx_glyph_normal(lay->glyph));
	lv_obj_remove_style(lay->icon, &sx_style_panel_plate, 0);
	lv_obj_add_style(lay->icon, &sx_style_panel_plate, 0);
	lv_obj_set_style_radius(lay->icon, SX_TILE_PLATE_R, 0);
	lv_obj_set_size(lay->icon, side, side);
	lv_obj_align(lay->icon, LV_ALIGN_TOP_LEFT, inset, inset);
	lv_obj_set_style_text_align(lay->label, LV_TEXT_ALIGN_LEFT, 0);
	// The metadata line has a slot of SX_TILE_SUB_H px, and in the larger sizes
	// its glyphs are taller than that: the slot takes the line's own height, or
	// the bottom of every descender is cut off. A name takes the second line of a
	// tile that has no metadata at any size -- whole words, the second one moving
	// down -- and dots off on a tile whose band is spoken for.
	bool very_large = (fonts_text_size() >= FONTS_TEXT_HUGE);
	int sub_h = LV_MAX(SX_TILE_SUB_H, lv_font_get_line_height(SUBTITLE_FONTS[0]));
	int sub_y = tile_down(lay, lay->scale) - inset - 4 - sub_h;
	int name_y = LV_MAX(sub_y - 4 - line_h, inset + side);
	// The first line of the caption is pinned to the same height on every tile, so
	// a name long enough for two lines grows downwards into the band under it
	// instead of lifting its first line above the neighbouring tile -- tiles read
	// as a row of captions, not as a row of blocks of their own height. A tile that
	// uses that band for its line of metadata keeps a single line and dots the name
	// off, which is what a name too long for the tile should do anyway.
	lv_obj_set_size(lay->label, width, (lay->caption_band ? 2 : 1) * line_h);
	lv_obj_align(lay->label, LV_ALIGN_TOP_LEFT, inset, name_y);
	// Text is counted in lines, not in pixels: LVGL carries a caption that
	// stopped fitting down over the tile's edge unless it is told how many
	// lines it has. Where the band under the name is the metadata's, the name
	// has one line and ends in an ellipsis where it has to; the other slots
	// are given their height outright and take every line they fill.
	lv_label_set_max_lines(lay->label, (very_large && !lay->caption_band) ? 1 : 0);
	lv_obj_set_size(lay->subtitle, width, sub_h);
	lv_obj_align(lay->subtitle, LV_ALIGN_TOP_LEFT, inset, sub_y);
	lv_label_set_max_lines(lay->subtitle, 1);
	tile_subtitle_fill(lay->subtitle, width);
	lv_obj_set_hidden(lay->subtitle, false);
}

static void tile_layout_measure(tile_layout_t *lay) {
	tile_text_t *src = lv_obj_get_user_data(lay->label);
	bool plated = tile_plated(lay);
	if (src) {
		src->centred = !plated;
	}
	if (plated) {
		tile_measure_plated(lay);
	} else {
		tile_measure_centred(lay);
	}
}

static void tile_layout_resized(void) {
	for (tile_layout_t *lay = tile_layouts; lay; lay = lay->next) {
		tile_layout_measure(lay);
	}
	// The caption's cut is measured in the box the label really has, and the
	// box only becomes real on the next layout pass: ask for it here, so the
	// tiles are cut for the new size in the same frame the switch draws.
	for (tile_layout_t *lay = tile_layouts; lay; lay = lay->next) {
		lv_obj_update_layout(lay->label);
		tile_text_t *src = (tile_text_t *)lv_obj_get_user_data(lay->label);
		if (src && src->tag) {
			tile_text_apply(lay->label, src);
		}
	}
}

static void tile_layout_freed(lv_event_t *e) {
	tile_layout_t *lay = (tile_layout_t *)lv_event_get_user_data(e);
	tile_layout_t **p = &tile_layouts;
	while (*p && *p != lay) {
		p = &(*p)->next;
	}
	if (*p) {
		*p = lay->next;
	}
	free(lay);
}

static void tile_layout_attach(lv_obj_t *tile, lv_obj_t *icon, lv_obj_t *label, lv_obj_t *subtitle, int width,
							   int height, const grid_entry_t *entry) {
	tile_layout_t *lay = calloc(1, sizeof(*lay));
	if (!lay) {
		return;
	}
	lay->tile = tile;
	lay->icon = icon;
	lay->label = label;
	lay->subtitle = subtitle;
	lay->glyph = entry->icon;
	lay->active = entry->active;
	lay->width = width;
	lay->height = height;
	lay->scale = 256;
	lay->caption_band = entry->subtitle == NULL;
	lay->next = tile_layouts;
	tile_layouts = lay;
	lv_obj_add_event_cb(tile, tile_layout_freed, LV_EVENT_DELETE, lay);
	static bool registered;
	if (!registered) {
		fonts_register_change(tile_layout_resized);
		registered = true;
	}
	tile_layout_measure(lay);
}

static tile_layout_t *tile_layout_of(const lv_obj_t *tile) {
	tile_layout_t *lay = tile_layouts;
	while (lay && lay->tile != tile) {
		lay = lay->next;
	}
	return lay;
}

void gridpage_set_scale(lv_obj_t *grid, int scale, int words) {
	if (!grid) {
		return;
	}
	int full = 0, across = 0;
	uint32_t children = lv_obj_get_child_count(grid);
	for (uint32_t i = 0; i < children; i++) {
		lv_obj_t *tile = lv_obj_get_child(grid, (int32_t)i);
		tile_layout_t *lay = tile_layout_of(tile);
		if (!lay) {
			continue; // a button or a stand-in among the tiles
		}
		if (lay->scale != words) {
			lay->scale = words;
			tile_layout_measure(lay);
		}
		full = lay->width;
		across = tile_across(lay, scale);
		lv_obj_set_size(tile, across, tile_down(lay, scale));
	}
	if (!full) {
		return;
	}
	// As many to a row as at the full size: what the row gives up goes to its two
	// sides, and the gaps stay.
	int body = lv_obj_get_width(grid) - 2 * SX_BODY_PAD_L;
	int columns = (body + GRID_GAP) / (full + GRID_GAP);
	int side = SX_BODY_PAD_L + (columns > 0 ? columns * (full - across) / 2 : 0);
	lv_obj_set_style_pad_left(grid, side, 0);
	lv_obj_set_style_pad_right(grid, side, 0);
}

void gridpage_set_look(grid_look_t wanted) {
	if (gridpage_look() == wanted) {
		return;
	}
	look = wanted;
	config_set_int("ui", "tiles_look", wanted);
	config_save();
	tile_layout_resized();
}

// What is on wears the accent: the plate, and the words that say so.
static void tile_show_active(lv_obj_t *tile) {
	tile_layout_t *lay = tile_layout_of(tile);
	if (!lay || !lay->active) {
		return;
	}
	bool on = lay->active();
	if (on == lv_obj_has_state(lay->icon, LV_STATE_CHECKED)) {
		return;
	}
	lv_obj_set_state(lay->icon, LV_STATE_CHECKED, on);
	lv_obj_set_state(lay->subtitle, LV_STATE_CHECKED, on);
}

static void refresh_subtitles(lv_obj_t *grid) {
	for (uint32_t i = 0; i < lv_obj_get_child_count(grid); i++) {
		lv_obj_t *tile = lv_obj_get_child(grid, i);
		if (lv_obj_get_child_count(tile) <= TILE_SUBTITLE_CHILD)
			continue;
		lv_obj_t *sub = lv_obj_get_child(tile, TILE_SUBTITLE_CHILD);
		tile_subtitle_fill(sub, lv_obj_get_style_width(sub, 0));
		tile_show_active(tile);
	}
}

static void grid_load_cb(lv_event_t *e) { refresh_subtitles(lv_event_get_user_data(e)); }

void gridpage_refresh(lv_obj_t *grid) {
	if (grid) {
		refresh_subtitles(grid);
	}
}

void gridpage_reserve_bottom(lv_obj_t *grid, int room) {
	if (grid) {
		lv_obj_set_style_pad_bottom(grid, SX_BODY_PAD_L + room, 0);
	}
}

void gridpage_set_tile(lv_obj_t *grid, int index, const lv_image_dsc_t *icon, const char *label) {
	if (!grid || index < 0 || index >= (int)lv_obj_get_child_count(grid)) {
		return;
	}
	lv_obj_t *tile = lv_obj_get_child(grid, index);
	if (!tile) {
		return;
	}
	tile_layout_t *lay = tile_layout_of(tile);
	if (icon && lay) {
		lay->glyph = icon;
		tile_layout_measure(lay);
	}
	if (label) {
		lv_obj_t *tile_label = lv_obj_get_child(tile, TILE_LABEL_CHILD);
		tile_text_set(tile_label, (tile_text_t *)lv_obj_get_user_data(tile_label), label);
	}
}

static void add_tile(lv_obj_t *grid, const grid_entry_t *entry, int width, int height) {
	if (!entry->label) {
		lv_obj_t *spacer = lv_obj_create(grid);
		lv_obj_remove_style_all(spacer);
		lv_obj_set_size(spacer, width, height);
		lv_obj_set_clickable(spacer, false);
		lv_obj_set_scrollable(spacer, false);
		lv_obj_set_event_bubble(spacer, true);
		return;
	}
	lv_obj_t *tile = lv_btn_create(grid);
	lv_obj_set_size(tile, width, height);
	lv_obj_add_style(tile, &sx_style_panel, 0);
	sx_card_frame(tile);
	lv_obj_add_style(tile, &sx_style_panel_press, LV_STATE_PRESSED);
	lv_obj_add_style(tile, &sx_style_panel_press, LV_STATE_PRESSED);
	lv_obj_set_style_radius(tile, TILE_RADIUS, 0);
	lv_obj_set_style_shadow_width(tile, 0, 0);
	lv_obj_set_style_pad_all(tile, 0, 0); // the tile is laid out by hand (tile_layout_measure)

	// Presses bubble up to the grid so a swipe can start on a tile: the whole
	// page has to be draggable, not just the gaps between the tiles.
	lv_obj_set_event_bubble(tile, true);

	lv_obj_set_scrollable(tile, false);

	// The glyph, and in the extended look the plate under it: one object, the
	// plate being its background.
	lv_obj_t *icon = lv_image_create(tile);
	lv_image_set_src(icon, entry->icon);
	lv_image_set_inner_align(icon, LV_IMAGE_ALIGN_CENTER);
	lv_obj_add_style(icon, &sx_style_panel_icon_action, 0);
	if (entry->active) {
		lv_obj_add_style(icon, &sx_style_panel_accent, LV_STATE_CHECKED);
	}

	lv_obj_t *label = lv_label_create(tile);
	lv_obj_add_style(label, &sx_style_panel_text, 0);
	lv_obj_set_style_text_font(label, &font_ui_24_bold, 0);
	tile_text_t *name_text = tile_text_attach(label);
	// The caption is dotted by the word above, in the font and width it has
	// now; LVGL's own dots would cut that cut again, somewhere in the middle
	// of a word. Where the keeper attached, the label is left to wrap, and it
	// has nothing to wrap -- the cut text fits by construction. Where it did
	// not, the old phrase dots stay in charge.
	lv_label_set_long_mode(label, name_text ? LV_LABEL_LONG_WRAP : LV_LABEL_LONG_DOT);
	lv_obj_t *subtitle = sx_label(tile, &font_ui_20, &sx_style_panel_text2);
	lv_label_set_long_mode(subtitle, LV_LABEL_LONG_DOT);
	lv_obj_set_user_data(subtitle, (void *)entry->subtitle);
	if (entry->active) {
		lv_obj_add_style(subtitle, &sx_style_panel_action, LV_STATE_CHECKED);
	}
	// Where the three sit inside the tile, in the look and at the font of the
	// moment -- and again every time either is switched while the page is open.
	tile_layout_attach(tile, icon, label, subtitle, width, height, entry);
	tile_text_set(label, name_text, entry->label);

	if (entry->target) {
		lv_obj_add_event_cb(tile, target_cb, LV_EVENT_CLICKED, entry->target);
	} else if (entry->action) {
		lv_obj_add_event_cb(tile, action_cb, LV_EVENT_CLICKED, (void *)entry->action);
	} else {
		lv_obj_add_event_cb(tile, unavailable_cb, LV_EVENT_CLICKED, (void *)entry->label);
		lv_obj_set_style_opa(icon, LV_OPA_40, 0);
		lv_obj_add_style(label, &sx_style_panel_text2, 0);
	}

	// The press is watched on every tile, whether or not it answers a hold: the
	// word lives with the control, not with the page, so a hold here must not be
	// able to swallow a tap on another grid -- the launcher's among them -- once
	// the reader has gone there without pressing another tile on the way.
	lv_obj_add_event_cb(tile, tile_pressed_cb, LV_EVENT_PRESSED, NULL);
	if (entry->hold) {
		lv_obj_add_event_cb(tile, tile_hold_cb, LV_EVENT_LONG_PRESSED, (void *)entry->hold);
	}
}

void gridpage_set_entries(lv_obj_t *grid, gui_config_t *cfg, const grid_entry_t *entries, int count, int columns,
						  int rows, bool clear_corner_buttons) {
	if (!grid) {
		return;
	}
	lv_obj_clean(grid);
	// A page emptied while it was stepped back (gridpage_set_scale()) kept the
	// sides it had then.
	lv_obj_set_style_pad_hor(grid, SX_BODY_PAD_L, 0);

	(void)rows;
	(void)clear_corner_buttons;
	int usable_w = cfg->screen_width - SX_BODY_PAD_L - SX_BODY_PAD_R;
	int tile_w = (usable_w - (columns - 1) * GRID_GAP) / columns;
	int tile_h = cfg->screen_height >= 800 ? SX_TILE_H_R1 : SX_TILE_H_R3;

	for (int i = 0; i < count; i++) {
		add_tile(grid, &entries[i], tile_w, tile_h);
	}
	refresh_subtitles(grid);
}

lv_obj_t *gridpage_build(lv_obj_t *screen, gui_config_t *cfg, const grid_entry_t *entries, int count, int columns,
						 int rows, bool clear_corner_buttons) {
	lv_obj_add_style(screen, &theme_style_screen, 0);

	int top = clear_corner_buttons ? settingsrow_content_top(cfg) : cfg->top_bar_height;

	lv_obj_t *grid = lv_obj_create(screen);
	lv_obj_set_size(grid, lv_pct(100), cfg->screen_height - top);
	lv_obj_align(grid, LV_ALIGN_TOP_LEFT, 0, top);
	lv_obj_set_style_bg_opa(grid, 0, 0);
	lv_obj_set_style_border_width(grid, 0, 0);
	lv_obj_set_style_radius(grid, 0, 0);
	lv_obj_set_style_pad_all(grid, SX_BODY_PAD_L, 0);
	// Under a 2.0 header the body starts at SX_BODY_TOP itself, with no margin
	// of its own above the first row.
	if (clear_corner_buttons) {
		lv_obj_set_style_pad_top(grid, 0, 0);
	}
	lv_obj_set_style_pad_gap(grid, GRID_GAP, 0);
	gridpage_set_scrolling(grid);
	// Whether a page of tiles wants the band's dissolve is not said here. The
	// pages that do scroll their tiles -- Music, Streaming, Wireless -- want it:
	// a tile row disappearing under the header's foot is cut exactly as a list row
	// is. The main menu's desktops do not, and they say so themselves
	// (main_menu.c, sx_frame.h).

	lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
	// START on the main axis, not CENTER: the tile size is computed for a full
	// `columns` x `rows` grid, so a page with fewer entries reads as that grid
	// with empty places. Centring would drift an odd tile into the middle of
	// its row, giving that page a shape no other one has.
	lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);

	gridpage_set_entries(grid, cfg, entries, count, columns, rows, clear_corner_buttons);
	lv_obj_add_event_cb(screen, grid_load_cb, LV_EVENT_SCREEN_LOAD_START, grid);
	lv_obj_add_event_cb(screen, grid_load_cb, LV_EVENT_REFRESH, grid);

	// The player can be pulled in from any tiled page.
	player_sheet_attach_drag(grid, true);
	// Presses die here (the tiles bubble only one level up), so the grid must
	// carry the swipe-back drag itself, like the lists do.
	switcher_attach_back_gesture(grid);

	// Handed back for the same reason: a caller that wants a gesture of its own
	// on the page has to put it on this object, because nothing below it
	// bubbles any further.
	return grid;
}

void gridpage_set_scrolling(lv_obj_t *grid) {
	if (!grid) {
		return;
	}
	lv_obj_set_scrollable(grid, true);
	lv_obj_set_scroll_dir(grid, LV_DIR_VER);
	lv_obj_set_scrollbar_mode(grid, LV_SCROLLBAR_MODE_ACTIVE);
	// No give past either end, so the page does not bounce under a pull from
	// the bottom edge, which belongs to the album carousel
	// (coverflow_attach_edge).
	lv_obj_set_scroll_elastic(grid, false);
}

// How long the scrollbar stays up when a page that scrolls is shown: long
// enough to be seen, short enough not to sit over the tiles.
#define SCROLL_HINT_MS 1500

static lv_timer_t *scroll_hint_timer;
static lv_obj_t *scroll_hint_grid;

static void scroll_hint_end_cb(lv_timer_t *timer) {
	(void)timer;
	scroll_hint_timer = NULL; // a repeat count of one deletes the timer after this call
	if (scroll_hint_grid) {
		lv_obj_set_scrollbar_mode(scroll_hint_grid, LV_SCROLLBAR_MODE_ACTIVE);
		scroll_hint_grid = NULL;
	}
}

void gridpage_hint_scroll(lv_obj_t *grid) {
	if (!grid || !lv_obj_is_scrollable(grid)) {
		return;
	}
	// The page's real size: on its first showing nothing has laid it out yet.
	lv_obj_update_layout(grid);
	if (lv_obj_get_scroll_top(grid) + lv_obj_get_scroll_bottom(grid) <= 0) {
		return; // everything fits, nothing to hint at
	}
	if (scroll_hint_timer) {
		lv_timer_delete(scroll_hint_timer);
		scroll_hint_timer = NULL;
		if (scroll_hint_grid && scroll_hint_grid != grid) {
			lv_obj_set_scrollbar_mode(scroll_hint_grid, LV_SCROLLBAR_MODE_ACTIVE);
		}
	}
	scroll_hint_grid = grid;
	lv_obj_set_scrollbar_mode(grid, LV_SCROLLBAR_MODE_ON);
	scroll_hint_timer = lv_timer_create(scroll_hint_end_cb, SCROLL_HINT_MS, NULL);
	lv_timer_set_repeat_count(scroll_hint_timer, 1);
}

// What the empty panel was built with, so it can go back to saying "scan"
// after it has said "no card", and the check that waits for the card.
typedef struct {
	const lv_image_dsc_t *icon;
	const char *text;
	lv_timer_t *card_timer;
	void (*card_back)(void);
} empty_panel_t;

// How often a panel saying "no card" looks for the card again.
#define CARD_CHECK_MS 1000

lv_obj_t *gridpage_empty_panel(lv_obj_t *screen, gui_config_t *cfg, const lv_image_dsc_t *icon, const char *text,
							   lv_event_cb_t scan_cb) {
	int top = settingsrow_content_top(cfg);

	lv_obj_t *panel = lv_obj_create(screen);
	lv_obj_remove_style_all(panel);
	lv_obj_set_size(panel, lv_pct(100), cfg->screen_height - top);
	lv_obj_align(panel, LV_ALIGN_TOP_LEFT, 0, top);
	lv_obj_set_style_pad_hor(panel, cfg->padding * 2, 0);
	lv_obj_set_style_pad_bottom(panel, cfg->padding * 2, 0);
	lv_obj_set_style_pad_row(panel, 22, 0);
	lv_obj_set_scrollable(panel, false);
	lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_hidden(panel, true);

	lv_obj_t *picture = lv_image_create(panel);
	lv_image_set_src(picture, icon);
	lv_obj_add_style(picture, &theme_style_icon, 0);
	lv_obj_set_style_image_recolor_opa(picture, LV_OPA_COVER, 0);

	lv_obj_t *label = lv_label_create(panel);
	lv_label_set_text(label, tr(text));
	lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(label, lv_pct(100));
	lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_add_style(label, &sx_style_panel_text2, 0);
	lv_obj_set_style_text_font(label, &font_ui_24, 0);

	lv_obj_t *button = lv_btn_create(panel);
	lv_obj_set_size(button, 240, 68);
	// The accent with its own ink (sx_style_accent): white on the 2.0 dark
	// theme's light accent was barely readable.
	lv_obj_add_style(button, &sx_style_accent, 0);
	lv_obj_add_style(button, &sx_style_panel_press, LV_STATE_PRESSED);
	lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(button, SX_CARD_R, 0);
	lv_obj_set_style_shadow_width(button, 0, 0);
	lv_obj_add_event_cb(button, scan_cb, LV_EVENT_CLICKED, NULL);

	lv_obj_t *button_label = lv_label_create(button);
	lv_label_set_text(button_label, tr("scan"));
	lv_obj_set_style_text_font(button_label, &font_ui_24, 0);
	lv_obj_center(button_label);

	empty_panel_t *state = calloc(1, sizeof(*state));
	if (state) {
		state->icon = icon;
		state->text = text;
	}
	lv_obj_set_user_data(panel, state);

	return panel;
}

// The panel's picture, line and button, in the order gridpage_empty_panel()
// creates them.
static void empty_panel_say(lv_obj_t *panel, const lv_image_dsc_t *icon, const char *text, bool button) {
	lv_image_set_src(lv_obj_get_child(panel, 0), icon);
	lv_label_set_text(lv_obj_get_child(panel, 1), tr(text));
	lv_obj_set_hidden(lv_obj_get_child(panel, 2), !button);
}

static void stop_card_check(empty_panel_t *state) {
	if (state && state->card_timer) {
		lv_timer_pause(state->card_timer);
	}
}

static void card_check_cb(lv_timer_t *timer) {
	lv_obj_t *panel = lv_timer_get_user_data(timer);
	empty_panel_t *state = lv_obj_get_user_data(panel);
	// Only while the panel is up on the page on show; a page left behind looks
	// again when it is opened.
	if (!state || lv_obj_is_hidden(panel) || lv_obj_get_screen(panel) != lv_screen_active()) {
		lv_timer_pause(timer);
		return;
	}
	if (gui_card_available()) {
		lv_timer_pause(timer);
		if (state->card_back) {
			state->card_back();
		}
	}
}

void gridpage_show_no_card(lv_obj_t *grid, lv_obj_t *panel, void (*card_back)(void)) {
	if (grid) {
		lv_obj_set_hidden(grid, true);
	}
	if (!panel) {
		return;
	}
	empty_panel_say(panel, &icon_sd_card, usb_storage_active() ? "usb_storage_shared" : "sd_card_missing", false);
	lv_obj_set_hidden(panel, false);

	empty_panel_t *state = lv_obj_get_user_data(panel);
	if (!state) {
		return;
	}
	state->card_back = card_back;
	if (!state->card_timer) {
		state->card_timer = lv_timer_create(card_check_cb, CARD_CHECK_MS, panel);
	}
	lv_timer_resume(state->card_timer);
}

void gridpage_show_empty(lv_obj_t *grid, lv_obj_t *panel, bool empty) {
	if (grid) {
		if (empty) {
			lv_obj_set_hidden(grid, true);
		} else {
			lv_obj_set_hidden(grid, false);
		}
	}
	if (panel) {
		empty_panel_t *state = lv_obj_get_user_data(panel);
		stop_card_check(state);
		if (state) {
			empty_panel_say(panel, state->icon, state->text, true);
		}
		if (empty) {
			lv_obj_set_hidden(panel, false);
		} else {
			lv_obj_set_hidden(panel, true);
		}
	}
}
