#include "fwupdate.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/confirm.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/sx_card.h"
#include "src/gui/shell/theme.h"
#include "src/gui/shell/units.h"
#include "src/system/core/config.h"
#include "src/system/core/lang.h"
#include "src/system/device/firmware.h"
#include "src/system/device/ota.h"
#include "src/system/device/system.h"

lv_obj_t *fwupdate_screen;

// ---------------------------------------------------------------------------
// From the card, which is how every update ends (firmware.h)
//
//   battery below 30% and not charging -> refuse, and say why
//   no update file on the card         -> say so
//   otherwise                          -> ask, then restart into recovery
// ---------------------------------------------------------------------------

#define FIRMWARE_MIN_BATTERY_PERCENT 30

// On success the screen fades out and this does not return. What went wrong
// stays up until it is dismissed: one of the two asks not to switch off.
static void firmware_confirmed(void *user) {
	(void)user;
	firmware_update_result_t result = firmware_update_start();
	if (result == FIRMWARE_UPDATE_BOOTMODE_UNCERTAIN) {
		confirm_notice("system_update_firmware", "system_update_bootmode_failed");
	} else if (result != FIRMWARE_UPDATE_SIMULATED) {
		confirm_notice("system_update_firmware", "system_update_prepare_failed");
	}
}

void fwupdate_from_card_cb(lv_event_t *e) {
	(void)e;

	// Charge check first, like the stock player: an update that loses power
	// halfway leaves the device in recovery with a half-written kernel, the one
	// failure here that cannot be undone from the UI. An unreadable level must
	// not block the update: the reader returns "!!" when it cannot find the
	// gauge (the host build, and any firmware naming that sysfs node
	// differently), and refusing to update over a battery nobody can measure
	// would be the opposite of useful.
	char *percent_text = read_battery_percent();
	int percent = 100;
	if (percent_text && percent_text[0] >= '0' && percent_text[0] <= '9') {
		percent = atoi(percent_text);
	}
	bool charging = read_battery_charging();

	if (percent < FIRMWARE_MIN_BATTERY_PERCENT && !charging) {
		gui_notify_popup("system_battery_warning");
		return;
	}

	char path[512];
	if (!firmware_update_file_find(path, sizeof(path))) {
		gui_notify_popup("system_update_file_missing");
		return;
	}
	printf("firmware: update file %s\n", path);
	confirm_show("system_update_firmware", "system_update_confirm", "system_update", firmware_confirmed, NULL);
}

// ---------------------------------------------------------------------------
// The page: one card that says where things stand with one button under it, and
// what is new below when there is something new
// ---------------------------------------------------------------------------

#define POLL_MS 250

// What a look found is offered for this long after it; then it is time for another.
#define RELEASE_FRESH_MS (30 * 60 * 1000)

static enum {
	SHOW_INSTALLED, // the version installed, and what the last look said if anything
	SHOW_CHECKING,
	SHOW_RELEASE, // a newer one, and what went wrong with its download if anything
	SHOW_DOWNLOADING,
	SHOW_READY, // on the card
} show;

static const char *said; // a tag, under the version
static uint32_t found_at;

static lv_obj_t *content, *status_card, *bar, *button, *notes_card, *notes_box, *tests_switch;
static lv_timer_t *poll_timer;

static bool file_on_card(void) { return firmware_update_file_find((char[512]){0}, 512); }

static bool test_builds(void) { return config_get_bool("update", "test_builds", false); }

// ---------------------------------------------------------------------------
// release notes
// ---------------------------------------------------------------------------

// Marks where bold text starts or stops in the output of inline_text().
#define BOLD_MARK '\x01'

// Space above a heading, and above whatever follows a blank line.
#define NOTES_GAP 10
#define BULLET_INDENT 18

static char notes_line[1024];

// A line of the Markdown GitHub keeps, with its inline marks resolved: "**"
// and "__" become BOLD_MARK, links keep their text, images go, and code marks
// go. A pair left unclosed is dropped rather than making the rest bold.
static void inline_text(const char *p, const char *end, char *out, size_t size) {
	size_t o = 0;
	size_t last_mark = 0;
	int marks = 0;
	while (p < end && o + 1 < size) {
		if (end - p >= 2 && ((p[0] == '*' && p[1] == '*') || (p[0] == '_' && p[1] == '_'))) {
			last_mark = o;
			marks++;
			out[o++] = BOLD_MARK;
			p += 2;
			continue;
		}
		if (*p == '`') {
			p++;
			continue;
		}
		if (*p == '[' || (*p == '!' && end - p >= 2 && p[1] == '[')) {
			const char *open = *p == '!' ? p + 1 : p;
			const char *close = memchr(open, ']', (size_t)(end - open));
			const char *stop = close && close + 1 < end && close[1] == '(' ? memchr(close, ')', (size_t)(end - close)) : NULL;
			if (stop) {
				if (*p == '[') {
					for (const char *c = open + 1; c < close && o + 1 < size; c++) {
						out[o++] = *c;
					}
				}
				p = stop + 1;
				continue;
			}
		}
		out[o++] = *p++;
	}
	// A line too long for the buffer ends at a whole letter.
	if (p < end) {
		size_t cut = o;
		while (cut > 0 && ((unsigned char)out[cut - 1] & 0xC0) == 0x80) {
			cut--;
		}
		o = cut > 0 && (unsigned char)out[cut - 1] >= 0xC0 ? cut - 1 : o;
	}
	if (marks % 2 && last_mark < o) {
		memmove(out + last_mark, out + last_mark + 1, o - last_mark - 1);
		o--;
	}
	while (o > 0 && out[o - 1] == ' ') {
		o--;
	}
	out[o] = '\0';
}

// Removes the bold marks from `text`, for a heading that is bold throughout.
static void strip_marks(char *text) {
	char *w = text;
	for (const char *r = text; *r; r++) {
		if (*r != BOLD_MARK) {
			*w++ = *r;
		}
	}
	*w = '\0';
}

// A paragraph, the stretches between bold marks in the bold face, wrapping at
// the width it is given.
static lv_obj_t *notes_rich(lv_obj_t *parent, const char *text) {
	lv_obj_t *group = lv_spangroup_create(parent);
	lv_obj_set_clickable(group, false);
	// The width of the notes and the height of the content: the lines wrap.
	// A bullet narrows it to what is left beside the bullet.
	lv_obj_set_size(group, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_add_style(group, &theme_style_text, 0);
	lv_obj_set_style_text_font(group, &font_ui_22, 0);

	bool bold = false;
	const char *p = text;
	while (*p) {
		const char *stop = strchr(p, BOLD_MARK);
		size_t len = stop ? (size_t)(stop - p) : strlen(p);
		if (len > 0) {
			char piece[sizeof(notes_line)];
			memcpy(piece, p, len);
			piece[len] = '\0';
			lv_span_t *span = lv_spangroup_add_span(group);
			lv_span_set_text(span, piece);
			if (bold) {
				lv_style_set_text_font(lv_span_get_style(span), &font_ui_22_bold);
			}
		}
		if (!stop) {
			break;
		}
		bold = !bold;
		p = stop + 1;
	}
	lv_spangroup_refresh(group);
	return group;
}

static lv_obj_t *notes_label(lv_obj_t *parent, const char *text, const lv_font_t *font) {
	lv_obj_t *label = lv_label_create(parent);
	lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
	lv_label_set_text(label, text);
	lv_obj_add_style(label, &theme_style_text, 0);
	lv_obj_set_style_text_font(label, font, 0);
	return label;
}

// Nothing of its own to see or to press: it only holds the lines.
static lv_obj_t *notes_holder(lv_obj_t *parent, lv_flex_flow_t flow) {
	lv_obj_t *box = lv_obj_create(parent);
	lv_obj_set_size(box, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_style_bg_opa(box, 0, 0);
	lv_obj_set_style_border_width(box, 0, 0);
	lv_obj_set_style_pad_all(box, 0, 0);
	lv_obj_set_clickable(box, false);
	lv_obj_set_scrollable(box, false);
	lv_obj_set_flex_flow(box, flow);
	return box;
}

// "- item": a bullet, and the text beside it wrapping under itself rather
// than under the bullet.
static lv_obj_t *notes_bullet(const char *text, int depth) {
	lv_obj_t *row = notes_holder(notes_box, LV_FLEX_FLOW_ROW);
	lv_obj_set_style_pad_left(row, depth * BULLET_INDENT, 0);
	lv_obj_set_style_pad_column(row, 8, 0);
	notes_label(row, "\xE2\x80\xA2", &font_ui_22); // U+2022
	lv_obj_t *body = notes_rich(row, text);
	lv_obj_set_width(body, 1);
	lv_obj_set_flex_grow(body, 1);
	return row;
}

// Fills the notes: "#" lines as bold headings, "**bold**" within a line, "-",
// "*" and "+" items as bullets (indented by their leading spaces, two per
// level), anything else as plain paragraphs. HTML comments are dropped, so is
// the line that only names the version, and blank lines become a gap.
static void render_notes(const char *md) {
	lv_obj_clean(notes_box);

	bool gap = false;
	bool any = false;
	const char *p = md;
	while (*p) {
		const char *eol = strchr(p, '\n');
		const char *end = eol ? eol : p + strlen(p);
		const char *next = eol ? eol + 1 : end;

		int spaces = 0;
		while (p < end && (*p == ' ' || *p == '\t')) {
			spaces += *p == '\t' ? 2 : 1;
			p++;
		}
		if (strncmp(p, "<!--", 4) == 0) {
			const char *close = strstr(p, "-->");
			p = close ? close + 3 : p + strlen(p);
			continue;
		}
		while (end > p && (end[-1] == '\r' || end[-1] == ' ')) {
			end--;
		}
		if (p == end) {
			gap = any;
			p = next;
			continue;
		}
		if (strncmp(p, "Sonix-Version:", 14) == 0) {
			p = next;
			continue;
		}

		lv_obj_t *item;
		if (*p == '#') {
			while (p < end && *p == '#') {
				p++;
			}
			while (p < end && *p == ' ') {
				p++;
			}
			inline_text(p, end, notes_line, sizeof(notes_line));
			strip_marks(notes_line);
			item = notes_label(notes_box, notes_line, &font_ui_22_bold);
			lv_obj_set_width(item, lv_pct(100));
			gap = any;
		} else if (end - p >= 2 && (*p == '-' || *p == '*' || *p == '+') && p[1] == ' ') {
			inline_text(p + 2, end, notes_line, sizeof(notes_line));
			int depth = spaces / 2;
			item = notes_bullet(notes_line, depth > 2 ? 2 : depth);
		} else {
			inline_text(p, end, notes_line, sizeof(notes_line));
			if (!notes_line[0]) {
				p = next;
				continue;
			}
			item = notes_rich(notes_box, notes_line);
		}

		if (gap) {
			lv_obj_set_style_margin_top(item, NOTES_GAP, 0);
		}
		gap = false;
		any = true;
		p = next;
	}

	if (!any) {
		lv_obj_set_width(notes_label(notes_box, tr("system_update_no_notes"), &font_ui_22), lv_pct(100));
	}
}

// ---------------------------------------------------------------------------
// what the card says
// ---------------------------------------------------------------------------

static void refresh_progress(void) {
	long done = 0, total = 0;
	ota_progress(&done, &total);
	char got[32], whole[32], text[128];
	units_bytes(got, sizeof(got), done);
	units_bytes(whole, sizeof(whole), total);
	snprintf(text, sizeof(text), "%s\n%s / %s", tr("downloading"), got, whole);
	sx_card_subtitle(status_card, text, false);
	sx_card_bar_set(bar, total > 0 ? (int)((long long)done * 100 / total) : 0);
}

static void refresh(void) {
	const char *version = ota_installed_version();
	char installed[128], title[160];
	snprintf(installed, sizeof(installed), tr("system_update_installed"), version[0] ? version : "\xE2\x80\x94");

	bool of_release = show == SHOW_RELEASE || show == SHOW_DOWNLOADING || show == SHOW_READY;
	if (of_release) {
		char size[32];
		units_bytes(size, sizeof(size), ota_release()->size);
		snprintf(title, sizeof(title), tr("system_update_version_size"), ota_release()->version, size);
	}
	sx_card_title(status_card, of_release ? title : installed);

	if (show == SHOW_DOWNLOADING) {
		refresh_progress();
	} else {
		const char *tag = show == SHOW_CHECKING ? "system_update_checking" : show == SHOW_READY ? "system_update_ready" : said;
		sx_card_subtitle(status_card, tag ? tr(tag) : of_release ? installed : "", false);
	}
	lv_obj_set_hidden(bar, show != SHOW_DOWNLOADING);

	bool running = show == SHOW_CHECKING || show == SHOW_DOWNLOADING;
	lv_label_set_text(lv_obj_get_child(button, 0), tr(running ? "cancel" : show == SHOW_RELEASE ? "system_update_download" : show == SHOW_READY ? "system_update" : "system_update_check"));
	sx_pill_set_active(button, !running);

	// Said anew: a change of language takes it for the "new releases" of a service
	// where the two are one word.
	sx_card_title(notes_card, tr("system_update_notes"));
	lv_obj_set_hidden(notes_card, !of_release);
	lv_obj_update_layout(content);
	lv_obj_readjust_scroll(content, LV_ANIM_OFF); // the page may have become the shorter
}

static void show_state(int next, const char *tag) {
	show = next;
	said = tag;
	refresh();
}

static void check_finished(ota_result_t result) {
	switch (result) {
	case OTA_OK:
		found_at = lv_tick_get();
		show_state(SHOW_RELEASE, NULL);
		render_notes(ota_release()->notes);
		break;
	case OTA_UP_TO_DATE:
		show_state(SHOW_INSTALLED, "system_update_latest");
		break;
	case OTA_NO_NETWORK:
		show_state(SHOW_INSTALLED, "system_update_no_wifi");
		break;
	case OTA_CANCELLED:
		show_state(SHOW_INSTALLED, NULL);
		break;
	default:
		show_state(SHOW_INSTALLED, "system_update_check_failed");
		break;
	}
}

static void download_finished(ota_result_t result) {
	const char *tag = result == OTA_OK ? "system_update_ready" : result == OTA_NO_CARD ? "system_no_card" : result == OTA_NO_SPACE ? "system_update_no_space" : result == OTA_CORRUPT ? "system_update_corrupt" : result == OTA_CANCELLED ? NULL : "system_update_download_failed";
	show_state(result == OTA_OK ? SHOW_READY : SHOW_RELEASE, tag);
	// It takes minutes, and there are better places to spend them.
	if (tag && lv_screen_active() != fwupdate_screen) {
		gui_notify_popup(tag);
	}
}

static void poll_cb(lv_timer_t *timer) {
	ota_state_t state = ota_state();
	if (state != OTA_FINISHED) {
		if (show == SHOW_DOWNLOADING && lv_screen_active() == fwupdate_screen) {
			refresh_progress();
		}
		return;
	}
	ota_result_t result = ota_result();
	ota_acknowledge();
	lv_timer_pause(timer);
	if (show == SHOW_CHECKING) {
		check_finished(result);
	} else if (show == SHOW_DOWNLOADING) {
		download_finished(result);
	}
}

// Stopped at once here; the worker may take a while to let go of a server that
// says nothing, and until then another start is refused.
static void cancel_running(void) {
	ota_cancel();
	if (ota_state() == OTA_FINISHED) {
		return; // it was done already: poll_cb says with what
	}
	lv_timer_pause(poll_timer);
	show_state(show == SHOW_DOWNLOADING ? SHOW_RELEASE : SHOW_INSTALLED, NULL);
}

static void button_cb(lv_event_t *e) {
	lv_obj_scroll_to_y(content, 0, LV_ANIM_ON); // what comes of it is said over the button
	switch (show) {
	case SHOW_CHECKING:
	case SHOW_DOWNLOADING:
		cancel_running();
		return;
	case SHOW_READY:
		if (file_on_card()) {
			fwupdate_from_card_cb(e);
		} else {
			show_state(SHOW_RELEASE, "system_update_file_missing");
		}
		return;
	case SHOW_INSTALLED:
	case SHOW_RELEASE:
		break;
	}
	bool download = show == SHOW_RELEASE;
	if (!(download ? ota_download_start() : ota_check_start(test_builds()))) {
		gui_notify_popup("system_update_busy");
		return;
	}
	show_state(download ? SHOW_DOWNLOADING : SHOW_CHECKING, NULL);
	lv_timer_resume(poll_timer);
}

// What was found, or not found, was found by the other setting. A file on the
// card stays there, and can be installed from it.
static void tests_cb(lv_event_t *e) {
	config_set_bool("update", "test_builds", lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED));
	config_save();
	if (show == SHOW_CHECKING) {
		ota_cancel();
		lv_timer_pause(poll_timer); // even when it has just been done
	}
	if (show != SHOW_DOWNLOADING) {
		show_state(SHOW_INSTALLED, NULL);
	}
}

// The language and the size of the text may have changed since, what the page
// said may be over, and the card may be another.
static void loaded_cb(lv_event_t *e) {
	(void)e;
	if (show == SHOW_READY && !file_on_card()) {
		show = SHOW_RELEASE;
		said = NULL;
	}
	if (show == SHOW_RELEASE && lv_tick_elaps(found_at) > RELEASE_FRESH_MS) {
		show = SHOW_INSTALLED;
	}
	if (show == SHOW_INSTALLED) {
		said = NULL;
	}
	refresh();
	if (!lv_obj_is_hidden(notes_card)) {
		render_notes(ota_release()->notes);
	}
}

static void build_page(gui_config_t *cfg) {
	content = settingsrow_page(fwupdate_screen, cfg, "system_update_firmware");

	status_card = sx_card_create(content);
	sx_card_title(status_card, "");
	sx_card_subtitle(status_card, "", false);
	bar = sx_card_bar(status_card, 0);
	button = sx_card_action(status_card, tr("system_update_check"), button_cb, NULL);

	notes_card = sx_card_create(content);
	sx_card_title(notes_card, tr("system_update_notes"));
	notes_box = notes_holder(notes_card, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(notes_box, 2, 0);

	settingsrow_action(content, "system_update_from_sd", fwupdate_from_card_cb, NULL);

	settingsrow_switch_card(content, "system_update_tests", "system_update_tests_note", &tests_switch, tests_cb);
	lv_obj_set_state(tests_switch, LV_STATE_CHECKED, test_builds());

	poll_timer = lv_timer_create(poll_cb, POLL_MS, NULL);
	lv_timer_pause(poll_timer);
	refresh();

	lv_obj_add_event_cb(fwupdate_screen, loaded_cb, LV_EVENT_SCREEN_LOAD_START, NULL);
	switcher_attach_back_gesture(fwupdate_screen);
}

void fwupdate_init(gui_config_t *cfg) {
	(void)cfg;
	if (!ota_available()) {
		return;
	}
	fwupdate_screen = lv_obj_create(NULL);
	gui_page_defer(fwupdate_screen, build_page);
}
