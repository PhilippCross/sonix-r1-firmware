#include "svcui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/nowplaying/queueundo.h"
#include "src/gui/shell/confirm.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/spinner.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/sx_card.h"
#include "src/gui/shell/sx_frame.h"
#include "src/gui/shell/sx_palette.h"
#include "src/gui/shell/sx_sheet.h"
#include "src/gui/shell/sx_styles.h"
#include "src/gui/shell/sx_toast.h"
#include "src/gui/shell/sx_tokens.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/lang.h"
#include "src/system/playback/device_state.h"
#include "src/system/streaming/podcastcache.h"
#include "src/system/streaming/provider.h"

// See svcui.h.

const char *svcui_track_source(const char *path) {
	if (!path || !path[0])
		return "";
	const stream_provider_t *provider = stream_provider_for_path(path);
	if (provider)
		return tr(provider->id);
	if (podcastcache_is_episode(path))
		return "RSS";
	return tr("home_search_card");
}

void svcui_track_caption(const char *path, const char *detail, char *out, size_t size) {
	if (!out || !size)
		return;
	const char *source = svcui_track_source(path);
	snprintf(out, size, "%s%s%s", source, source[0] && detail && detail[0] ? " · " : "", detail ? detail : "");
}

// From one button of the header to the next.
#define HEADER_STEP (56 + 6)

lv_obj_t *svcui_header_button(lv_obj_t *screen, gui_config_t *cfg, int slot, const lv_image_dsc_t *glyph, lv_event_cb_t cb, void *user) {
	lv_obj_t *button = lv_btn_create(screen);
	lv_obj_set_size(button, 56, 56);
	lv_obj_set_style_bg_opa(button, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(button, 0, 0);
	lv_obj_set_style_shadow_width(button, 0, 0);
	lv_obj_set_style_pad_all(button, 0, 0);
	// The header's own target size, without moving the glyph: 72 x 72 by
	// the handoff, of which 56 are drawn.
	lv_obj_set_ext_click_area(button, (SX_HEADER_BTN - 56) / 2);
	lv_obj_align(button, LV_ALIGN_TOP_RIGHT, -cfg->padding - slot * HEADER_STEP, cfg->padding + cfg->top_bar_height);
	lv_obj_t *icon = lv_image_create(button);
	lv_image_set_src(icon, glyph);
	lv_obj_add_style(icon, &sx_style_icon, 0);
	lv_obj_center(icon);
	if (cb) {
		lv_obj_add_event_cb(button, cb, LV_EVENT_CLICKED, user);
	}
	return button;
}

void svcui_header_button_light(lv_obj_t *button, bool on) {
	lv_obj_t *icon = lv_obj_get_child(button, 0);
	lv_obj_remove_style(icon, &sx_style_icon_accent, 0);
	if (on) {
		lv_obj_add_style(icon, &sx_style_icon_accent, 0);
	}
}

void svcui_save_list_ask(const char *folder, int count, bool saving, void (*yes)(void *), void (*no)(void *)) {
	char note[420];
	lv_snprintf(note, sizeof(note), tr("svc_save_list_note"), count, folder);
	sx_sheet_open(&(sx_sheet_t){
		.title = tr(saving ? "downloads_stop_saving_question" : "svc_save_list_question"),
		.subtitle = saving ? tr("downloads_stop_saving_note") : note,
		.cancel_label = tr("cancel"),
		.action_label = tr(saving ? "downloads_stop" : "svc_save_list"),
		.on_action = yes,
		.on_dismiss = no,
	});
}

lv_obj_t *svcui_group(lv_obj_t *parent, const char *text) {
	lv_obj_t *label = sx_label(parent, &font_ui_17, &sx_style_text2);
	lv_obj_set_style_text_letter_space(label, 1, 0);
	lv_obj_set_size(label, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_style_pad_top(label, 14, 0);
	lv_obj_set_style_pad_bottom(label, 6, 0);
	lv_obj_set_style_pad_left(label, 6, 0);
	lv_label_set_text(label, text ? text : "");
	return label;
}

lv_obj_t *svcui_nav_card(lv_obj_t *parent, const char *title, const char *subtitle, lv_event_cb_t cb, void *user) {
	lv_obj_t *card = sx_card_create(parent);
	sx_card_title(card, title ? title : "");
	if (subtitle && subtitle[0]) {
		sx_card_subtitle(card, subtitle, false);
	}
	sx_card_chevron(card);
	if (cb) {
		sx_card_on_click(card, cb, user);
	}
	return card;
}

lv_obj_t *svcui_column(lv_obj_t *screen, gui_config_t *cfg) {
	int top = settingsrow_content_top(cfg);
	lv_obj_t *c = sx_box(screen);
	lv_obj_set_size(c, cfg->screen_width - 2 * SX_BODY_PAD_L, cfg->screen_height - top);
	lv_obj_set_pos(c, SX_BODY_PAD_L, top);
	lv_obj_set_style_pad_row(c, SX_CARD_GAP, 0);
	lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_scroll_dir(c, LV_DIR_VER);
	lv_obj_set_scrollable(c, true);
	lv_obj_set_clickable(c, true); // a drag from the gaps between the cards scrolls too
	lv_obj_set_scrollbar_mode(c, LV_SCROLLBAR_MODE_OFF);
	sx_frame_reserve_bottom(c);
	return c;
}

lv_obj_t *svcui_note(lv_obj_t *parent, const char *text) {
	lv_obj_t *label = lv_label_create(parent);
	lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(label, lv_pct(100));
	lv_obj_add_style(label, &sx_style_text2, 0);
	lv_obj_set_style_text_font(label, &font_ui_20, 0);
	lv_obj_set_style_pad_hor(label, 6, 0);
	lv_obj_set_style_pad_top(label, 4, 0);
	lv_obj_set_style_pad_bottom(label, 12, 0);
	lv_obj_set_style_text_line_space(label, 4, 0);
	lv_obj_set_clickable(label, false);
	lv_label_set_text(label, text ? text : "");
	return label;
}

lv_obj_t *svcui_empty(lv_obj_t *screen, gui_config_t *cfg) {
	lv_obj_t *label = lv_label_create(screen);
	lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(label, cfg->screen_width - 2 * SX_BODY_PAD_L - 12);
	lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_add_style(label, &sx_style_text2, 0);
	lv_obj_set_style_text_font(label, &font_ui_24, 0);
	lv_obj_align(label, LV_ALIGN_TOP_MID, 0, settingsrow_content_top(cfg) + 100);
	lv_obj_set_clickable(label, false);
	svcui_empty_show(label, false);
	lv_obj_set_hidden(label, true);
	return label;
}

void svcui_empty_show(lv_obj_t *empty, bool searched) {
	lv_label_set_text(empty, tr(searched ? "lists_nothing_found" : "svc_empty"));
	lv_obj_set_hidden(empty, false);
}

void svcui_corner(lv_obj_t *queue, lv_obj_t *search, bool signed_in) {
	lv_obj_set_hidden(search, !signed_in);
	lv_obj_set_x(queue, lv_obj_get_style_x(search, LV_PART_MAIN) - (signed_in ? HEADER_STEP : 0));
}

void svcui_playlist_line(const char *owner, int tracks, char *out, size_t size) {
	char count[64];
	lv_snprintf(count, sizeof(count), tr(tracks == 1 ? "medialist_album_tracks_one" : "medialist_album_tracks"), tracks);
	snprintf(out, size, "%s%s%s", owner ? owner : "", owner && owner[0] ? " \xC2\xB7 " : "", count);
}

void svcui_format_name(char *format, size_t size) {
	char *unit = strstr(format, " kbps");
	if (!unit) {
		return;
	}
	*unit = '\0';
	char shown[96];
	lv_snprintf(shown, sizeof(shown), tr("unit_kbps"), format);
	snprintf(format, size, "%s", shown);
}

void svcui_ask_sign_out(const char *service, const char *account, void (*sign_out)(void *user)) {
	char title[128], message[256];
	lv_snprintf(title, sizeof(title), tr("svc_sign_out_of"), service);
	lv_snprintf(message, sizeof(message), tr("sign_out_confirm_note"), account && account[0] ? account : service);
	confirm_show(title, message, "leave", sign_out, NULL);
}

float svcui_hue(const char *name) { return sx_palette_hue_of_name(name && name[0] ? name : "?"); }
lv_color_t svcui_tone(const char *name) { return sx_placeholder_tone(svcui_hue(name)); }

// ---------------------------------------------------------------------------
// Queueing, with "Undo"
//
// The two lines the Library's rows offer, said the 2.0 way: what went where
// in the toast, and Undo -- the queue's one undo (queueundo.h), the same the
// library lists and the player use, so an Undo here puts the queue back
// exactly as it was, whatever moved meanwhile.
// ---------------------------------------------------------------------------

int svcui_queue(const char *const *paths, int count, playlist_queue_where_t where, const char *what) {
	int queued = queue_undo_add_paths(paths, count, where);
	if (queued <= 0) {
		return 0; // the reason has been said
	}
	char line[320];
	lv_snprintf(line, sizeof(line), tr(where == PLAYLIST_QUEUE_NEXT ? "svc_queued_next" : "svc_queued_end"), what && what[0] ? what : "");
	// Without "Undo" when nothing was queued before: the set became the queue,
	// and taking it out again would be emptying it.
	queue_undo_commit(line);
	return queued;
}

void svcui_star_toast(bool on, const char *on_key, const char *off_key, const char *what, void (*undo)(void *user), void *user) {
	char line[320];
	lv_snprintf(line, sizeof(line), tr(on ? on_key : off_key), what && what[0] ? what : "");
	if (undo) {
		sx_toast_undo(line, undo, user);
	} else {
		sx_toast(line);
	}
}

#define SPINNER_PLATE 88

lv_obj_t *svcui_spinner(lv_obj_t *screen) {
	// On a plate of its own: a track on its way is waited for with its list on
	// the screen, and an arc alone was lost among the titles under it.
	lv_obj_t *plate = lv_obj_create(screen);
	lv_obj_remove_style_all(plate);
	lv_obj_add_style(plate, &sx_style_surface, 0);
	lv_obj_set_style_radius(plate, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_size(plate, SPINNER_PLATE, SPINNER_PLATE);
	lv_obj_set_scrollable(plate, false);
	lv_obj_set_clickable(plate, false);
	lv_obj_center(plate);
	lv_obj_t *spin = spinner_create(plate, &icon_loader_big);
	lv_obj_add_style(spin, &sx_style_icon2, 0);
	lv_obj_center(spin);
	lv_obj_set_hidden(plate, true);
	return plate;
}

lv_obj_t *svcui_bar(lv_obj_t *screen) {
	lv_obj_t *bar = lv_obj_create(screen);
	lv_obj_remove_style_all(bar);
	lv_obj_set_size(bar, lv_pct(100), 60);
	lv_obj_set_style_pad_hor(bar, SX_BODY_PAD_L, 0);
	lv_obj_set_pos(bar, 0, SX_BODY_TOP);
	lv_obj_set_style_pad_column(bar, SX_PILL_GAP, 0);
	lv_obj_set_scrollable(bar, false);
	lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_hidden(bar, true);
	// The bar covers the top of the page, and a press on it never reached the
	// screen: the swipe back has to start here as well.
	switcher_attach_back_gesture(bar);
	return bar;
}

lv_obj_t *svcui_bar_button(lv_obj_t *bar, const char *key, lv_event_cb_t cb, void *user, lv_obj_t **label_out) {
	lv_obj_t *btn = lv_btn_create(bar);
	sx_pill_style(btn);
	lv_obj_set_style_pad_hor(btn, 24, 0);
	lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, user);
	lv_obj_t *label = lv_label_create(btn);
	lv_label_set_text(label, tr(key));
	lv_obj_set_style_text_font(label, &font_ui_22, 0);
	lv_obj_center(label);
	if (label_out)
		*label_out = label;
	return btn;
}

lv_obj_t *svcui_bar_note(lv_obj_t *bar) {
	lv_obj_t *note = lv_obj_create(bar);
	lv_obj_remove_style_all(note);
	lv_obj_set_height(note, LV_SIZE_CONTENT);
	lv_obj_set_flex_grow(note, 1); // what the buttons leave of the width
	lv_obj_set_style_pad_left(note, SX_PILL_GAP, 0);
	lv_obj_set_style_pad_column(note, 6, 0);
	lv_obj_set_scrollable(note, false);
	lv_obj_set_clickable(note, false);
	lv_obj_set_flex_flow(note, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(note, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_t *tick = lv_image_create(note);
	lv_image_set_src(tick, &icon_check_small);
	lv_obj_add_style(tick, &sx_style_icon_accent, 0);
	lv_obj_t *label = lv_label_create(note);
	lv_obj_add_style(label, &sx_style_text2, 0);
	lv_obj_set_style_text_font(label, &font_ui_20, 0);
	lv_obj_set_flex_grow(label, 1);
	lv_obj_set_hidden(note, true);
	return note;
}

void svcui_bar_note_set(lv_obj_t *note, const char *text, bool done) {
	bool says = text && text[0];
	lv_obj_set_hidden(note, !says);
	if (!says)
		return;
	lv_obj_set_hidden(lv_obj_get_child(note, 0), !done);
	lv_label_set_text(lv_obj_get_child(note, 1), text);
}
