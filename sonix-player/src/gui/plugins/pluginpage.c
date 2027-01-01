#include "pluginpage.h"

#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "chart.h"
#include "screenpage.h"
#include "lvgl/src/misc/cache/instance/lv_image_cache.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/library/filechange.h"
#include "src/gui/nowplaying/cover.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/searchfield.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/sx_card.h"
#include "src/gui/shell/sx_palette.h"
#include "src/gui/shell/sx_styles.h"
#include "src/gui/shell/sx_toast.h"
#include "src/gui/shell/sx_tokens.h"
#include "src/gui/shell/theme.h"
#include "src/gui/shell/toast.h"
#include "src/gui/streaming/svcui.h"
#include "src/system/core/json.h"
#include "src/system/core/lang.h"
#include "src/system/core/utils.h"
#include "src/system/device/system.h"
#include "src/system/net/http.h"
#include "src/system/playback/device_state.h"
#include "src/system/plugins/pluginrun.h"
#include "src/system/plugins/plugins.h"
#include "storepage.h"

#define VIEWS 8	 // how deep a plugin's pages go
#define ITEMS 1000 // lines on one page
#define ITEMS_AT_ONCE 40 // made at a time; the rest when the list is scrolled to them
#define OPEN_SIZE 512
#define COVER 56
#define COVERS 60 // pictures one page may have
#define PLAY_MAX 200
#define TILES 24 // pictures in one grid
#define TILE_GAP 12
#define PICTURE 340 // one by itself
#define KEPT 16 // of the pictures that came by an address: going back to them is at once
#define KEPT_MOST (96 * 1024)
#define PICTURE_MOST (512 * 1024)
#define PICTURE_SECS 15

typedef struct {
	char open[OPEN_SIZE], input[OPEN_SIZE];
	char *page; // as the plugin wrote it, NULL until it did
	int scroll;
	int seconds; // what it asked for to be made again in, 0: as any
	bool old;	 // something was changed on a page after it, which may show here
} view_t;

typedef struct {
	char id[PLUGIN_ID_SIZE], open[OPEN_SIZE], input[OPEN_SIZE], now[OPEN_SIZE];
	int seconds;
	unsigned ticket;
	pluginrun_result_t how;
	char *page;
} job_t;

static gui_config_t *cfg;
static lv_obj_t *screen, *title, *column, *spinner, *gear, *input_screen, *input_title, *field, *value_screen, *value_title, *value_field;
static char plugin_id[PLUGIN_ID_SIZE], plugin_name[64];
static view_t views[VIEWS];
static int depth = -1;
static bool visiting; // opened on one of its pages from somewhere else
static unsigned ticket;
static bool busy, stale, to_top;
static char field_open[OPEN_SIZE], gear_open[OPEN_SIZE], value_open[OPEN_SIZE];
static int value_seconds;
static lv_timer_t *again_timer; // for a page that asks to be fetched once more

static void load(const char *instead);
static void load_as(const char *instead, const char *input, int seconds);
static void paint(void);
static void push(const char *open, const char *input);

// A swipe that began on a line is not a tap on it.
static bool dragged(void) { return player_sheet_drag_active() || switcher_back_drag_active(); }

static void view_clear(view_t *view) {
	free(view->page);
	memset(view, 0, sizeof(*view));
}

// All the pages one goes back to from here are made again then.
static void before_it_old(void) {
	for (int i = 0; i < depth; i++)
		views[i].old = true;
}

// ---------------------------------------------------------------------------
// covers: the pictures of tracks beside the lines that name one, and those of an address,
// found while the page is already on the screen
// ---------------------------------------------------------------------------

typedef struct {
	unsigned page;
	int count;
	struct {
		int at, size; // which of `covers`
		char from[OPEN_SIZE]; // a file, or an address
	} want[COVERS];
} covers_job_t;

typedef struct {
	unsigned page;
	int at;
	cover_image_t image;
} cover_done_t;

static volatile unsigned painted; // which painting of the page is on the screen
static struct {
	lv_obj_t *icon;
	cover_image_t image;
} covers[COVERS];
static int cover_count;

static pthread_mutex_t kept_lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
	char from[OPEN_SIZE];
	void *body;
	size_t size;
} kept[KEPT];
static int kept_next;

static void kept_clear(void) {
	pthread_mutex_lock(&kept_lock);
	for (int i = 0; i < KEPT; i++) {
		free(kept[i].body);
		memset(&kept[i], 0, sizeof(kept[i]));
	}
	pthread_mutex_unlock(&kept_lock);
}

static bool from_address(const char *url, int size, cover_image_t *out) {
	bool made = false, known = false;
	pthread_mutex_lock(&kept_lock);
	for (int i = 0; i < KEPT && !known; i++)
		if (kept[i].body && !strcmp(kept[i].from, url)) {
			known = true;
			made = cover_load_image_memory(kept[i].body, kept[i].size, size, size, COVER_FIT_COVER, out);
		}
	pthread_mutex_unlock(&kept_lock);
	char *body = NULL;
	size_t length = 0;
	if (known || !http_get(url, &body, &length, PICTURE_MOST, PICTURE_SECS))
		return made;
	made = cover_load_image_memory(body, length, size, size, COVER_FIT_COVER, out);
	if (made && length <= KEPT_MOST) {
		pthread_mutex_lock(&kept_lock);
		free(kept[kept_next].body);
		snprintf(kept[kept_next].from, sizeof(kept[0].from), "%s", url);
		kept[kept_next].body = body;
		kept[kept_next].size = length;
		kept_next = (kept_next + 1) % KEPT;
		pthread_mutex_unlock(&kept_lock);
	} else
		free(body);
	return made;
}

// The corners in the picture itself: a clip would be worked out again for every frame of
// a list that moves.
static void round_corners(cover_image_t *image, int radius, lv_color_t ground) {
	int w = (int)image->dsc.header.w, h = (int)image->dsc.header.h;
	uint16_t *at = (uint16_t *)image->pixels;
	for (int y = 0; at && y < radius && y < h / 2; y++)
		for (int x = 0; x < radius && x < w / 2; x++) {
			float dx = (float)radius - (float)x - 0.5f, dy = (float)radius - (float)y - 0.5f, over = sqrtf(dx * dx + dy * dy) - (float)radius + 0.5f;
			if (over <= 0)
				continue;
			int of = over >= 1 ? 255 : (int)(over * 255);
			int const corner[4] = {y * w + x, y * w + w - 1 - x, (h - 1 - y) * w + x, (h - 1 - y) * w + w - 1 - x};
			for (int i = 0; i < 4; i++) {
				lv_color_t was = lv_color_make((uint8_t)(at[corner[i]] >> 11 << 3), (uint8_t)((at[corner[i]] >> 5 & 63) << 2), (uint8_t)((at[corner[i]] & 31) << 3));
				at[corner[i]] = lv_color_to_u16(lv_color_mix(ground, was, (uint8_t)of));
			}
		}
}

static void covers_clear(void) { // after the widgets that show them
	painted++;
	for (int i = 0; i < cover_count; i++) {
		if (covers[i].image.pixels)
			lv_image_cache_drop(&covers[i].image.dsc);
		cover_free(&covers[i].image);
	}
	memset(covers, 0, sizeof(covers));
	cover_count = 0;
}

static void cover_done(void *user) {
	cover_done_t *done = user;
	int i = done->at;
	if (done->page == painted && i < cover_count && !covers[i].image.pixels) {
		if (done->image.dsc.header.w > COVER) // not one of a line, which its widget rounds
			round_corners(&done->image, SX_ROW_THUMB_R, sx_pal()->bg);
		covers[i].image = done->image;
		memset(&done->image, 0, sizeof(done->image));
		lv_image_set_src(covers[i].icon, &covers[i].image.dsc);
		lv_obj_set_style_image_recolor_opa(covers[i].icon, LV_OPA_TRANSP, 0);
		lv_obj_set_style_bg_opa(covers[i].icon, LV_OPA_TRANSP, 0);
	}
	cover_free(&done->image);
	free(done);
}

static void *covers_worker(void *user) {
	covers_job_t *job = user;
	thread_be_background("plugin covers");
	for (int i = 0; i < job->count && job->page == painted; i++) {
		cover_done_t *done = calloc(1, sizeof(*done));
		if (!done)
			break;
		done->page = job->page;
		done->at = job->want[i].at;
		const char *from = job->want[i].from;
		int size = job->want[i].size;
		if (!(strncmp(from, "https://", 8) ? cover_thumb_load(from, false, size, &done->image) : from_address(from, size, &done->image)) || !gui_post(cover_done, done)) {
			cover_free(&done->image);
			free(done);
		}
	}
	free(job);
	return NULL;
}

static void covers_find(covers_job_t *job) {
	pthread_t thread;
	pthread_attr_t attr;
	if (!job)
		return;
	if (!job->count) {
		free(job);
		return;
	}
	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_attr_setstacksize(&attr, 512 * 1024);
	if (pthread_create(&thread, &attr, covers_worker, job))
		free(job);
	pthread_attr_destroy(&attr);
}

// ---------------------------------------------------------------------------
// the page
// ---------------------------------------------------------------------------

// What the line `index` of the page on the screen says under `key`; false: nothing.
static bool item_says(int index, const char *key, char *out, size_t size) {
	json_doc_t doc;
	out[0] = '\0';
	if (depth < 0 || !views[depth].page || !json_parse(views[depth].page, &doc))
		return false;
	bool said = json_obj_str(&doc, json_at(&doc, json_get(&doc, json_root(&doc), "items"), index), key, out, size) && out[0];
	json_free(&doc);
	return said;
}

// How long the program may be at what the line asks for.
static int item_seconds(int index) {
	json_doc_t doc;
	int seconds = 0;
	if (depth >= 0 && views[depth].page && json_parse(views[depth].page, &doc)) {
		seconds = (int)json_obj_long(&doc, json_at(&doc, json_get(&doc, json_root(&doc), "items"), index), "seconds", 0);
		json_free(&doc);
	}
	return seconds;
}

// Files of the card, by their way from its root.
static void play_item(int index) {
	json_doc_t doc;
	if (!json_parse(views[depth].page, &doc))
		return;
	int play = json_get(&doc, json_at(&doc, json_get(&doc, json_root(&doc), "items"), index), "play");
	const char *root = storage_sd_root();
	int count = doc.toks[play].type == JSON_ARRAY ? json_len(&doc, play) : 1;
	char(*paths)[512] = root ? calloc((size_t)LV_MIN(count, PLAY_MAX) + 1, sizeof(*paths)) : NULL;
	const char **list = calloc((size_t)LV_MIN(count, PLAY_MAX) + 1, sizeof(*list));
	int n = 0;
	for (int i = 0; paths && list && i < count && n < PLAY_MAX; i++) {
		char file[400];
		if (!json_str(&doc, doc.toks[play].type == JSON_ARRAY ? json_at(&doc, play, i) : play, file, sizeof(file)) || strstr(file, ".."))
			continue;
		if (snprintf(paths[n], sizeof(paths[n]), "%s/%s", root, file) < (int)sizeof(paths[n]) && access(paths[n], R_OK) == 0) {
			list[n] = paths[n];
			n++;
		}
	}
	if (n) {
		device_state_play_list(list, n, 0);
		player_sheet_open(true);
	} else
		toast_error("plugins_nothing_to_play");
	free(paths);
	free(list);
	json_free(&doc);
}

// The lines, by what a tap on them does.
static void play_cb(lv_event_t *e) {
	if (!dragged() && depth >= 0 && views[depth].page)
		play_item((int)(intptr_t)lv_event_get_user_data(e));
}

static void screen_cb(lv_event_t *e) {
	char argument[OPEN_SIZE];
	if (dragged() || !item_says((int)(intptr_t)lv_event_get_user_data(e), "screen", argument, sizeof(argument)))
		return;
	stale = true; // it may have left something behind: how far a film was watched
	before_it_old();
	screenpage_open(plugin_id, plugin_name, argument);
}

static void open_cb(lv_event_t *e) {
	char open[OPEN_SIZE];
	if (!dragged() && item_says((int)(intptr_t)lv_event_get_user_data(e), "open", open, sizeof(open)))
		push(open, "");
}

// Here and not on a page of its own: what comes takes the place of this one.
static void stay_cb(lv_event_t *e) {
	char open[OPEN_SIZE];
	int index = (int)(intptr_t)lv_event_get_user_data(e);
	if (!dragged() && !busy && item_says(index, "open", open, sizeof(open)))
		load_as(open, NULL, item_seconds(index));
}

// One of a grid of pictures.
static void tile_cb(lv_event_t *e) {
	json_doc_t doc;
	int value = (int)(intptr_t)lv_event_get_user_data(e);
	char open[OPEN_SIZE] = "";
	if (dragged() || depth < 0 || !views[depth].page || !json_parse(views[depth].page, &doc))
		return;
	int item = json_at(&doc, json_get(&doc, json_root(&doc), "items"), value >> 8);
	json_obj_str(&doc, json_at(&doc, json_get(&doc, item, "tiles"), value & 255), "open", open, sizeof(open));
	json_free(&doc);
	if (open[0])
		push(open, "");
}

// A line with a value to be typed anew.
static void edit_cb(lv_event_t *e) {
	char text[OPEN_SIZE];
	int index = (int)(intptr_t)lv_event_get_user_data(e);
	if (dragged() || busy || !item_says(index, "open", value_open, sizeof(value_open)))
		return;
	value_seconds = item_seconds(index);
	item_says(index, "title", text, sizeof(text));
	settingsrow_title_text(value_title, text);
	searchfield_set_hint(value_field, text);
	item_says(index, "edit", text, sizeof(text));
	lv_textarea_set_text(value_field, text);
	lv_textarea_set_cursor_pos(value_field, LV_TEXTAREA_CURSOR_LAST);
	searchfield_begin(value_field);
	switch_screen(value_screen);
}

static void value_cb(lv_event_t *e) {
	(void)e;
	char text[OPEN_SIZE];
	snprintf(text, sizeof(text), "%s", lv_textarea_get_text(value_field));
	stale = false;
	switch_screen_return_to(screen);
	load_as(value_open, text, value_seconds);
}

static void switch_cb(lv_event_t *e) { // the switch itself, not its card
	char open[OPEN_SIZE];
	if (item_says((int)(intptr_t)lv_obj_get_user_data(lv_event_get_current_target_obj(e)), "open", open, sizeof(open)))
		load(open);
}

static void choice_cb(lv_event_t *e) {
	int value = (int)(intptr_t)lv_event_get_user_data(e);
	char open[OPEN_SIZE];
	if (dragged() || !item_says(value >> 8, "open", open, sizeof(open) - 4))
		return;
	snprintf(open + strlen(open), 4, "%d", value & 255);
	load(open);
}

// A tab is the page itself from another side: going back leaves the page, and coming
// back to it finds the same tab.
static void tab_cb(lv_event_t *e) {
	json_doc_t doc;
	if (dragged() || depth < 0 || !views[depth].page || !json_parse(views[depth].page, &doc))
		return;
	char open[OPEN_SIZE] = "";
	json_obj_str(&doc, json_at(&doc, json_get(&doc, json_root(&doc), "tabs"), (int)(intptr_t)lv_event_get_user_data(e)), "open", open, sizeof(open));
	json_free(&doc);
	snprintf(views[depth].open, sizeof(views[depth].open), "%s", open);
	views[depth].input[0] = '\0';
	to_top = true;
	load(NULL);
}

static void gear_cb(lv_event_t *e) {
	(void)e;
	if (!dragged() && gear_open[0])
		push(gear_open, "");
}

static void field_cb(lv_event_t *e) {
	(void)e;
	if (dragged())
		return;
	searchfield_begin(field);
	switch_screen(input_screen);
}

static void accept_cb(lv_event_t *e) {
	(void)e;
	char text[OPEN_SIZE];
	snprintf(text, sizeof(text), "%s", lv_textarea_get_text(field));
	if (!text[0])
		return;
	switch_screen_return_to(screen);
	push(field_open, text);
}

static lv_obj_t *text_card(const char *text) {
	lv_obj_t *card = sx_card_create(column);
	lv_obj_t *label = lv_label_create(card);
	lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(label, lv_pct(100));
	lv_obj_add_style(label, &sx_style_panel_text, 0);
	lv_obj_set_style_text_font(label, &font_ui_22, 0);
	lv_obj_set_style_text_line_space(label, 4, 0);
	lv_label_set_text(label, text);
	return card;
}

static void trouble(const char *tag);

// Numbers of the page on their way into a picture of them.
static void bars_item(lv_obj_t *card, const json_doc_t *doc, int item) {
	chart_bars_t *of = calloc(1, sizeof(*of));
	int values = json_get(doc, item, "bars"), labels = json_get(doc, item, "labels"), says = json_get(doc, item, "says");
	if (!of)
		return;
	of->count = LV_MIN(json_len(doc, values), CHART_BARS);
	for (int i = 0; i < of->count; i++) {
		of->value[i] = json_long(doc, json_at(doc, values, i), 0);
		json_str(doc, json_at(doc, labels, i), of->label[i], sizeof(of->label[i]));
		json_str(doc, json_at(doc, says, i), of->say[i], sizeof(of->say[i]));
	}
	of->chosen = (int)json_obj_long(doc, item, "chosen", -1);
	lv_obj_t *line = NULL;
	if (says >= 0) {
		line = lv_label_create(card);
		lv_obj_set_width(line, lv_pct(100));
		lv_obj_add_style(line, &sx_style_panel_text2, 0);
		lv_obj_set_style_text_font(line, &font_ui_22, 0);
		lv_label_set_text(line, "");
	}
	if (of->count)
		chart_bars(card, of, line);
	free(of);
}

static void grid_item(lv_obj_t *card, const json_doc_t *doc, int item) {
	chart_grid_t of;
	memset(&of, 0, sizeof(of));
	int rows = json_get(doc, item, "grid"), names = json_get(doc, item, "rows"), marks = json_get(doc, item, "labels");
	of.rows = LV_MIN(json_len(doc, rows), CHART_ROWS);
	for (int i = 0; i < of.rows; i++) {
		char line[CHART_COLUMNS + 1] = "";
		json_str(doc, json_at(doc, rows, i), line, sizeof(line));
		of.columns = LV_MAX(of.columns, (int)strlen(line));
		for (int k = 0; line[k]; k++)
			of.level[i][k] = line[k] >= '0' && line[k] <= '9' ? (uint8_t)(line[k] - '0') : 0;
		json_str(doc, json_at(doc, names, i), of.row[i], sizeof(of.row[i]));
	}
	of.marks = LV_MIN(json_len(doc, marks), CHART_COLUMNS);
	for (int i = 0; i < of.marks; i++)
		json_str(doc, json_at(doc, marks, i), of.mark[i], sizeof(of.mark[i]));
	if (of.rows > 0 && of.columns > 0)
		chart_grid(card, &of);
}

// `icon` is to show the file of the card, or what the address leads to.
static bool picture_want(lv_obj_t *icon, const char *from, int size, covers_job_t *job) {
	const char *root = storage_sd_root();
	bool address = !strncmp(from, "https://", 8);
	if (cover_count == COVERS || !job || job->count == COVERS || (!address && (!root || strstr(from, ".."))))
		return false;
	char *to = job->want[job->count].from;
	if (snprintf(to, sizeof(job->want[0].from), "%s%s%s", address ? "" : root, address ? "" : "/", from) >= (int)sizeof(job->want[0].from))
		return false;
	job->want[job->count].size = size;
	job->want[job->count++].at = cover_count;
	covers[cover_count++].icon = icon;
	return true;
}

static lv_obj_t *picture_make(lv_obj_t *parent, const char *from, int size, covers_job_t *job) {
	lv_obj_t *image = lv_image_create(parent);
	lv_obj_set_size(image, size, size);
	lv_obj_set_style_radius(image, SX_ROW_THUMB_R, 0);
	lv_obj_set_style_bg_color(image, sx_placeholder_file(from, ""), 0);
	lv_obj_set_style_bg_opa(image, LV_OPA_COVER, 0);
	picture_want(image, from, size, job);
	return image;
}

// In as many lines as it takes, up to `lines`.
static void small_label(lv_obj_t *parent, const char *text, const lv_font_t *font, bool second, int width, int lines) {
	lv_point_t size;
	lv_text_get_size(&size, text, font, 0, 0, width, LV_TEXT_FLAG_NONE);
	lv_obj_t *label = lv_label_create(parent);
	lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
	lv_obj_set_size(label, width, LV_CLAMP(lv_font_get_line_height(font), size.y, lines * lv_font_get_line_height(font)));
	lv_obj_add_style(label, second ? &sx_style_text2 : &sx_style_text, 0);
	lv_obj_set_style_text_font(label, font, 0);
	lv_label_set_text(label, text);
}

// Pictures to choose from, two in a row.
static void tiles_item(const json_doc_t *doc, int item, int index, covers_job_t *job) {
	int tiles = json_get(doc, item, "tiles");
	lv_obj_t *grid = lv_obj_create(column);
	lv_obj_remove_style_all(grid);
	lv_obj_set_size(grid, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
	lv_obj_set_style_pad_gap(grid, TILE_GAP, 0);
	lv_obj_set_scrollable(grid, false);
	int side = (cfg->screen_width - SX_BODY_PAD_L - SX_BODY_PAD_R - TILE_GAP) / 2;
	for (int i = 0; i < json_len(doc, tiles) && i < TILES; i++) {
		char text[OPEN_SIZE];
		int one = json_at(doc, tiles, i);
		lv_obj_t *tile = lv_obj_create(grid);
		lv_obj_remove_style_all(tile);
		lv_obj_set_size(tile, side, LV_SIZE_CONTENT);
		lv_obj_set_flex_flow(tile, LV_FLEX_FLOW_COLUMN);
		lv_obj_set_style_pad_row(tile, 2, 0);
		lv_obj_set_style_pad_bottom(tile, 6, 0);
		lv_obj_set_scrollable(tile, false);
		lv_obj_set_style_opa(tile, LV_OPA_70, LV_STATE_PRESSED);
		json_obj_str(doc, one, "picture", text, sizeof(text));
		lv_obj_set_clickable(picture_make(tile, text, side, job), false);
		json_obj_str(doc, one, "title", text, 256);
		small_label(tile, text, &font_ui_22, false, side, 2);
		json_obj_str(doc, one, "note", text, 256);
		if (text[0])
			small_label(tile, text, &font_ui_18, true, side, 1);
		lv_obj_add_event_cb(tile, tile_cb, LV_EVENT_CLICKED, (void *)(intptr_t)(index << 8 | i));
	}
}

static void cover_item(lv_obj_t *card, const char *file, covers_job_t *job) {
	if (cover_count == COVERS || !job)
		return;
	lv_obj_t *icon = sx_card_icon(card, NULL);
	lv_obj_remove_style(icon, &sx_style_panel_icon, 0); // a picture has its own colours
	lv_obj_set_size(icon, COVER, COVER);
	lv_obj_set_style_margin_right(icon, 6, 0);
	lv_obj_set_style_radius(icon, 8, 0);
	lv_obj_set_style_clip_corner(icon, true, 0);
	lv_obj_set_style_bg_color(icon, sx_placeholder_file(file, ""), 0);
	lv_obj_set_style_bg_opa(icon, LV_OPA_COVER, 0);
	lv_image_set_src(icon, &icon_music2);
	sx_set_recolor(icon, sx_placeholder_ink(sx_placeholder_file(file, "")));
	picture_want(icon, file, COVER, job);
}

static lv_obj_t *item_group; // the lines that follow one another are one card
static int items_made;
static bool clearing;

// A list that is emptied moves as it gets shorter, and what comes with moving, more lines,
// must not come now: they would go into a group that is gone.
static void column_clear(void) {
	clearing = true;
	lv_obj_clean(column);
	clearing = false;
	covers_clear();
	item_group = NULL;
	items_made = 0;
}

static void item_make(const json_doc_t *doc, int item, int index, covers_job_t *job) {
	char name[256], note[512], value[96], file[OPEN_SIZE];
	void *which = (void *)(intptr_t)index;
	json_obj_str(doc, item, "title", name, sizeof(name));
	json_obj_str(doc, item, "note", note, sizeof(note));
	json_obj_str(doc, item, "value", value, sizeof(value));
	if (json_obj_bool(doc, item, "heading", false)) {
		svcui_group(column, name);
		item_group = NULL;
		return;
	}
	if (json_get(doc, item, "tiles") >= 0) {
		item_group = NULL;
		tiles_item(doc, item, index, job);
		return;
	}
	if (json_obj_str(doc, item, "picture", file, sizeof(file)) && file[0]) {
		item_group = NULL;
		lv_obj_t *row = lv_obj_create(column);
		lv_obj_remove_style_all(row);
		lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
		lv_obj_set_scrollable(row, false);
		lv_obj_align(picture_make(row, file, PICTURE, job), LV_ALIGN_TOP_MID, 0, 0);
		return;
	}
	if (json_obj_bool(doc, item, "button", false)) {
		item_group = NULL;
		lv_obj_t *button = sx_card_action(column, name, stay_cb, which);
		sx_pill_set_active(button, json_obj_bool(doc, item, "main", true));
		if (note[0])
			svcui_note(column, note);
		return;
	}
	if (json_get(doc, item, "bars") >= 0 || json_get(doc, item, "grid") >= 0 || json_get(doc, item, "choices") >= 0 || json_obj_str(doc, item, "big", file, sizeof(file))) {
		// These are cards of their own.
		item_group = NULL;
		lv_obj_t *card = sx_card_create(column);
		int choices = json_get(doc, item, "choices");
		if (choices < 0 && json_get(doc, item, "big") >= 0) {
			if (name[0]) {
				lv_obj_t *over = lv_label_create(card);
				lv_label_set_long_mode(over, LV_LABEL_LONG_WRAP);
				lv_obj_set_width(over, lv_pct(100));
				lv_obj_add_style(over, &sx_style_panel_text2, 0);
				lv_obj_set_style_text_font(over, &font_ui_22, 0);
				lv_label_set_text(over, name);
			}
			json_obj_str(doc, item, "big", file, sizeof(file));
			lv_obj_t *big = lv_label_create(card);
			lv_label_set_long_mode(big, LV_LABEL_LONG_WRAP);
			lv_obj_set_width(big, lv_pct(100));
			lv_obj_add_style(big, &sx_style_panel_text, 0);
			lv_obj_set_style_text_font(big, &font_ui_36_bold, 0);
			lv_label_set_text(big, file);
		} else if (name[0])
			sx_card_title(card, name);
		if (note[0]) {
			lv_obj_t *under = lv_label_create(card);
			lv_label_set_long_mode(under, LV_LABEL_LONG_WRAP);
			lv_obj_set_width(under, lv_pct(100));
			lv_obj_add_style(under, &sx_style_panel_text2, 0);
			lv_obj_set_style_text_font(under, &font_ui_22, 0);
			lv_label_set_text(under, note);
		}
		if (json_get(doc, item, "bars") >= 0)
			bars_item(card, doc, item);
		if (json_get(doc, item, "grid") >= 0)
			grid_item(card, doc, item);
		if (choices >= 0) {
			lv_obj_t *row = sx_card_pills(card);
			int chosen = (int)json_obj_long(doc, item, "chosen", -1);
			for (int i = 0; i < json_len(doc, choices) && i < 12; i++) {
				json_str(doc, json_at(doc, choices, i), value, sizeof(value));
				sx_pill_set_active(sx_pill(row, value, index << 8 | i, choice_cb), i == chosen);
			}
			sx_choice_reflow(row);
		} else if (json_obj_str(doc, item, "open", file, sizeof(file)) && file[0])
			sx_card_on_click(card, open_cb, which);
		return;
	}
	if (!item_group)
		item_group = sx_card_nav_group(column);
	lv_obj_t *card = sx_card_create(item_group);
	sx_card_title(card, name);
	if (note[0])
		sx_card_subtitle(card, note, false);
	if (value[0])
		sx_card_value(card, value);
	long share = json_obj_long(doc, item, "share", -1);
	if (share >= 0)
		sx_card_bar(card, LV_CLAMP(0, (int)share, 100));
	bool leads = json_obj_str(doc, item, "open", value, 4) && value[0], stays = json_obj_bool(doc, item, "stay", false);
	if (json_obj_str(doc, item, "cover", file, sizeof(file)) && file[0])
		cover_item(card, file, job);
	if (json_get(doc, item, "switch") >= 0) {
		lv_obj_t *toggle = sx_card_switch(card, switch_cb);
		lv_obj_set_user_data(toggle, which);
		lv_obj_set_state(toggle, LV_STATE_CHECKED, json_obj_bool(doc, item, "switch", false));
		if (leads)
			sx_card_on_click(card, stay_cb, which);
	} else if (json_get(doc, item, "edit") >= 0 && leads) {
		sx_card_on_click(card, edit_cb, which);
	} else if (json_get(doc, item, "screen") >= 0) {
		sx_card_on_click(card, screen_cb, which);
	} else if (json_get(doc, item, "play") >= 0) {
		if (json_get(doc, item, "cover") < 0)
			lv_obj_add_style(sx_card_icon(card, &icon_play_small), &sx_style_icon_accent, 0);
		sx_card_on_click(card, play_cb, which);
	} else if (leads) {
		if (!stays)
			sx_card_chevron(card);
		sx_card_on_click(card, stays ? stay_cb : open_cb, which);
	}
	sx_card_nav_item(card);
}

// The next lines of the page, up to `to`.
static void items_more(int to) {
	json_doc_t doc;
	if (depth < 0 || !views[depth].page || !json_parse(views[depth].page, &doc))
		return;
	covers_job_t *job = calloc(1, sizeof(*job));
	int items = json_get(&doc, json_root(&doc), "items"), count = LV_MIN(json_len(&doc, items), ITEMS);
	for (; items_made < count && items_made < to; items_made++)
		item_make(&doc, json_at(&doc, items, items_made), items_made, job);
	if (items_made == count && json_get(&doc, json_root(&doc), "note") >= 0) {
		char *text = malloc(4096);
		if (text && json_obj_str(&doc, json_root(&doc), "note", text, 4096) && text[0])
			svcui_note(column, text);
		free(text);
		items_made++; // once
	}
	json_free(&doc);
	if (job)
		job->page = painted;
	covers_find(job);
}

static void scrolled_cb(lv_event_t *e) {
	(void)e;
	if (!clearing && lv_obj_get_scroll_bottom(column) < lv_obj_get_height(column))
		items_more(items_made + ITEMS_AT_ONCE);
}

static bool items_left(void) {
	json_doc_t doc;
	if (depth < 0 || !views[depth].page || !json_parse(views[depth].page, &doc))
		return false;
	bool left = items_made < json_len(&doc, json_get(&doc, json_root(&doc), "items"));
	json_free(&doc);
	return left;
}

static void once_more_cb(lv_timer_t *timer) {
	lv_timer_pause(timer);
	if (lv_screen_active() != screen)
		stale = true; // when it is looked at again
	else if (!busy && depth >= 0)
		load(NULL);
}

static void paint(void) {
	if (depth < 0)
		return;
	view_t *view = &views[depth];
	column_clear();
	lv_timer_pause(again_timer);
	settingsrow_title_text(title, plugin_name);
	json_doc_t doc;
	if (!view->page)
		return;
	if (!json_parse(view->page, &doc) || doc.toks[json_root(&doc)].type != JSON_OBJECT) {
		trouble("plugins_page_failed");
		return;
	}
	int root = json_root(&doc);
	char *text = malloc(4096);
	bool gears = json_obj_str(&doc, root, "settings", gear_open, sizeof(gear_open)) && gear_open[0];
	lv_obj_set_hidden(gear, !gears);
	settingsrow_title_corner_slots(title, cfg, gears ? 2 : 1);
	if (json_obj_str(&doc, root, "title", text, 256) && text[0])
		settingsrow_title_text(title, text);
	int tabs = json_get(&doc, root, "tabs");
	if (json_len(&doc, tabs) > 0) {
		lv_obj_t *card = lv_obj_create(column), *row;
		lv_obj_remove_style_all(card);
		lv_obj_set_size(card, lv_pct(100), LV_SIZE_CONTENT);
		row = sx_card_pills(card);
		for (int i = 0; i < json_len(&doc, tabs) && i < 6; i++) {
			int tab = json_at(&doc, tabs, i);
			json_obj_str(&doc, tab, "title", text, 64);
			sx_pill_set_active(sx_pill(row, text, i, tab_cb), json_obj_bool(&doc, tab, "chosen", false));
		}
		sx_choice_reflow(row);
	}
	if (json_obj_str(&doc, root, "text", text, 4096) && text[0])
		text_card(text);
	int ask = json_get(&doc, root, "field");
	if (ask >= 0 && json_obj_str(&doc, ask, "open", field_open, sizeof(field_open))) {
		char hint[128];
		if (!json_obj_str(&doc, ask, "hint", hint, sizeof(hint)) || !hint[0])
			snprintf(hint, sizeof(hint), "%s", tr("search"));
		settingsrow_title_text(input_title, hint);
		searchfield_set_hint(field, hint);
		lv_textarea_set_text(field, json_obj_str(&doc, ask, "value", text, OPEN_SIZE) ? text : "");
		lv_obj_t *card = sx_card_create(column);
		sx_card_title(card, hint);
		if (text[0] && json_get(&doc, ask, "value") >= 0)
			sx_card_subtitle(card, text, false);
		lv_obj_add_style(sx_card_icon(card, &icon_search), &sx_style_icon_accent, 0);
		sx_card_chevron(card);
		sx_card_on_click(card, field_cb, NULL);
	}
	long again = json_obj_long(&doc, root, "refresh", -1); // 0: at once, there is more to do
	view->seconds = (int)json_obj_long(&doc, root, "seconds", 0);
	free(text);
	json_free(&doc);
	if (again >= 0) {
		lv_timer_set_period(again_timer, again ? (uint32_t)LV_MIN(again, 3600) * 1000 : 30);
		lv_timer_reset(again_timer);
		lv_timer_resume(again_timer);
	}
	int scroll = to_top ? 0 : view->scroll;
	to_top = false;
	// As many as it takes to stand where it stood.
	do {
		items_more(items_made + ITEMS_AT_ONCE);
		lv_obj_update_layout(column);
	} while (lv_obj_get_scroll_y(column) + lv_obj_get_scroll_bottom(column) < scroll && items_left());
	lv_obj_scroll_to_y(column, scroll, LV_ANIM_OFF);
}

static void again_cb(lv_event_t *e) {
	(void)e;
	load(NULL);
}

static void to_store_cb(lv_event_t *e) {
	(void)e;
	storepage_open_plugin(plugin_id);
}

static void trouble(const char *tag) {
	column_clear();
	lv_obj_set_hidden(gear, true);
	lv_obj_t *card = sx_card_create(column);
	sx_card_title(card, plugin_name);
	sx_card_subtitle(card, tr(tag), false);
	bool files = !strcmp(tag, "plugins_damaged") || !strcmp(tag, "plugins_not_here");
	sx_card_action(card, tr(files ? "plugins" : "stream_retry"), files ? to_store_cb : again_cb, NULL);
}

// ---------------------------------------------------------------------------
// asking for it
// ---------------------------------------------------------------------------

// Files the plugin has written something else into, or beside.
static void tell_changed(const json_doc_t *doc, int list) {
	const char *root = storage_sd_root();
	int count = LV_MIN(json_len(doc, list), ITEMS), n = 0;
	char **paths = root && count > 0 ? calloc((size_t)count, sizeof(*paths)) : NULL;
	for (int i = 0; paths && i < count; i++) {
		char file[OPEN_SIZE], path[OPEN_SIZE + 64];
		if (!json_str(doc, json_at(doc, list, i), file, sizeof(file)) || strstr(file, ".."))
			continue;
		snprintf(path, sizeof(path), "%s/%s", root, file);
		if ((paths[n] = strdup(path)))
			n++;
	}
	filechange_tell((const char *const *)paths, n);
	for (int i = 0; i < n; i++)
		free(paths[i]);
	free(paths);
}

// The page has done what it was for: `steps` back among the plugin's own, or, below zero,
// out of them to where they were opened from.
static void step_back(int steps) {
	if (steps < 0 || steps > depth) {
		while (depth > 0)
			view_clear(&views[depth--]);
		if (lv_screen_active() == screen)
			back_btn_cb(NULL);
		view_clear(&views[0]);
		return;
	}
	while (steps--)
		view_clear(&views[depth--]);
	if (views[depth].page)
		paint(); // as it was, while it is made again
	load(NULL);
}

static void done(void *user) {
	job_t *job = user;
	if (job->ticket == ticket && depth >= 0) {
		busy = false;
		lv_obj_set_hidden(spinner, true);
		view_t *view = &views[depth];
		if (job->page) {
			json_doc_t doc;
			char text[256];
			long steps = 0;
			if (json_parse(job->page, &doc)) {
				int root = json_root(&doc);
				if (json_obj_str(&doc, root, "toast", text, sizeof(text)) && text[0])
					sx_toast(text);
				tell_changed(&doc, json_get(&doc, root, "changed"));
				steps = json_obj_bool(&doc, root, "leave", false) ? -1 : json_obj_long(&doc, root, "back", 0);
				json_free(&doc);
			}
			if (steps)
				step_back((int)steps);
			else {
				free(view->page);
				view->page = job->page;
				job->page = NULL;
				paint();
			}
		} else {
			const char *tag = job->how == PLUGINRUN_NOT_HERE ? "plugins_not_here" : job->how == PLUGINRUN_DAMAGED ? "plugins_damaged" : job->how == PLUGINRUN_NO_ANSWER ? "plugins_no_answer" : "plugins_page_failed";
			if (view->page)
				toast_error(tag); // what was there is better than nothing
			else
				trouble(tag);
		}
	}
	free(job->page);
	free(job);
}

static void *worker(void *user) {
	job_t *job = user;
	job->page = pluginrun_page(job->id, job->open, job->input, job->now, job->seconds, job->ticket, &job->how);
	if (!gui_post(done, job)) {
		free(job->page);
		free(job);
	}
	return NULL;
}

// The loaded track, as the plugins name files. Not one of a service or a station.
static void loaded_track(char *out, size_t size) {
	const char *root = storage_sd_root();
	size_t length = root ? strlen(root) : 0;
	device_state_t state;
	device_state_get(&state);
	out[0] = '\0';
	if (!state.live && length && !strncmp(state.current_file, root, length) && state.current_file[length] == '/' && !strstr(state.current_file, "?track="))
		snprintf(out, size, "%s", state.current_file + length + 1);
}

static void load(const char *instead) { load_as(instead, NULL, 0); }

// `instead` and `input`: what to ask for in place of the page's own, this one time.
static void load_as(const char *instead, const char *input, int seconds) {
	job_t *job = calloc(1, sizeof(*job));
	if (!job || depth < 0) {
		free(job);
		return;
	}
	view_t *view = &views[depth];
	view->scroll = view->page ? lv_obj_get_scroll_y(column) : 0;
	stale = view->old = false;
	if (instead)
		before_it_old();
	snprintf(job->id, sizeof(job->id), "%s", plugin_id);
	snprintf(job->open, sizeof(job->open), "%s", instead ? instead : view->open);
	snprintf(job->input, sizeof(job->input), "%s", input ? input : view->input);
	loaded_track(job->now, sizeof(job->now));
	job->seconds = instead ? seconds : view->seconds;
	job->ticket = ticket = pluginrun_begin();
	if (!view->page)
		column_clear();
	lv_obj_set_hidden(spinner, false);
	busy = true;
	pthread_t thread;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_attr_setstacksize(&attr, 256 * 1024);
	if (pthread_create(&thread, &attr, worker, job)) {
		busy = false;
		lv_obj_set_hidden(spinner, true);
		free(job);
	}
	pthread_attr_destroy(&attr);
}

static void leave_view(void) {
	if (depth >= 0 && views[depth].page)
		views[depth].scroll = lv_obj_get_scroll_y(column);
}

static void push(const char *open, const char *input) {
	leave_view();
	if (depth + 1 == VIEWS) { // the oldest one but the first makes room
		free(views[1].page);
		memmove(&views[1], &views[2], sizeof(views[0]) * (VIEWS - 2));
		memset(&views[VIEWS - 1], 0, sizeof(views[0]));
		depth--;
	}
	depth++;
	view_clear(&views[depth]);
	snprintf(views[depth].open, sizeof(views[depth].open), "%s", open);
	snprintf(views[depth].input, sizeof(views[depth].input), "%s", input);
	load(NULL);
}

static bool has_parent(void) { return depth > 0; }

static bool back(void) {
	if (depth <= 0)
		return false;
	if (busy) {
		ticket = pluginrun_begin();
		busy = false;
		lv_obj_set_hidden(spinner, true);
	}
	view_clear(&views[depth]);
	depth--;
	if (views[depth].page)
		paint();
	else
		load(NULL);
	if (views[depth].page && views[depth].old)
		load(NULL);
	return true;
}

static void left_cb(lv_event_t *e) {
	(void)e;
	leave_view();
	kept_clear();
}

static void loaded_cb(lv_event_t *e) {
	(void)e;
	if (depth >= 0 && (!views[depth].page || stale) && !busy)
		load(NULL);
}

static void build(void) {
	if (screen)
		return;
	screen = lv_obj_create(NULL);
	column = settingsrow_page(screen, cfg, "plugins");
	title = settingsrow_page_title(screen);
	settingsrow_title_corner_slots(title, cfg, 1);
	svcui_header_button(screen, cfg, 0, &icon_refresh, again_cb, NULL);
	gear = svcui_header_button(screen, cfg, 1, &icon_music_settings, gear_cb, NULL);
	lv_obj_set_hidden(gear, true);
	lv_obj_add_event_cb(column, scrolled_cb, LV_EVENT_SCROLL, NULL);
	again_timer = lv_timer_create(once_more_cb, 1000, NULL);
	lv_timer_pause(again_timer);
	spinner = svcui_spinner(screen);
	switcher_attach_back_gesture(screen);
	switcher_set_back_guard(screen, back);
	switcher_set_back_guard_peek(screen, has_parent);
	lv_obj_add_event_cb(screen, loaded_cb, LV_EVENT_SCREEN_LOADED, NULL);
	lv_obj_add_event_cb(screen, left_cb, LV_EVENT_SCREEN_UNLOADED, NULL);
	input_screen = lv_obj_create(NULL);
	lv_obj_add_style(input_screen, &theme_style_screen, 0);
	input_title = settingsrow_title(input_screen, cfg, "search");
	field = searchfield_create(input_screen, cfg, "search");
	searchfield_keyboard(field, accept_cb);
	switcher_attach_back_gesture(input_screen);
	value_screen = lv_obj_create(NULL);
	lv_obj_add_style(value_screen, &theme_style_screen, 0);
	value_title = settingsrow_title(value_screen, cfg, "rename");
	value_field = searchfield_create(value_screen, cfg, "rename");
	searchfield_value(value_field, value_cb);
	switcher_attach_back_gesture(value_screen);
}

void pluginpage_init(gui_config_t *config) { cfg = config; }

lv_obj_t *pluginpage_screen(void) { return screen; }

static void views_from(const char *id, const char *open, const char *input) {
	for (int i = 0; i < VIEWS; i++)
		view_clear(&views[i]);
	depth = 0;
	snprintf(plugin_id, sizeof(plugin_id), "%s", id);
	snprintf(views[0].open, sizeof(views[0].open), "%s", open);
	snprintf(views[0].input, sizeof(views[0].input), "%s", input);
}

void pluginpage_open_at(const char *id, const char *name, const char *open, const char *input) {
	build();
	views_from(id, open, input);
	visiting = true;
	snprintf(plugin_name, sizeof(plugin_name), "%s", name);
	settingsrow_title_text(title, plugin_name);
	load(NULL);
	switch_screen(screen);
}

void pluginpage_open(const char *id, const char *name) {
	build();
	// Kept where it was left, unless that was a page of somebody else's asking.
	if (strcmp(id, plugin_id) || depth < 0 || visiting)
		views_from(id, "", "");
	visiting = false;
	snprintf(plugin_name, sizeof(plugin_name), "%s", name);
	if (views[depth].page)
		paint();
	stale = views[depth].page != NULL; // shown at once, and asked for again
	if (!views[depth].page)
		load(NULL);
	switch_screen(screen);
}
