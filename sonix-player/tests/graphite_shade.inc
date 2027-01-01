// SONIX_UI_TEST_SHADE: the control centre with every button it has, at rest and
// stretched, at each size of the text, and with each caption the sleep button can
// carry -- read by the rules of the settings (settings_audit): no word broken in
// two, no line cut, nothing past the card, and the card itself on the screen. The
// glyphs are all of one size, also those that change as their button turns on.
// Then the finger: a swipe up takes the card away from anywhere on the screen. And
// the names: of the network, of the headphones. And the modes that own the player,
// with the card over their pages and the buttons that would end them waiting.
#include "src/gui/settings/ccsettings.h"
#include "src/system/audio/eq.h"
#include "src/system/audio/usbdac.h"
#include "src/system/bluetooth/btreceiver.h"
#include "src/system/net/wifi.h"
#include "src/system/net/wifitransfer.h"
#include "src/system/playback/sleeptimer.h"

static const char *shade_network, *shade_headphones;
static enum { SHADE_NO_MODE, SHADE_DAC, SHADE_TRANSFER, SHADE_RECEIVER, SHADE_MODES } shade_mode;
bool __real_wifi_get_enabled(void);
bool __wrap_wifi_get_enabled(void) { return shade_network || __real_wifi_get_enabled(); }
void __real_wifi_get_status(wifi_status_t *out);
void __wrap_wifi_get_status(wifi_status_t *out) {
	__real_wifi_get_status(out);
	if (shade_network) {
		out->state = WIFI_STATE_CONNECTED;
		snprintf(out->ssid, sizeof(out->ssid), "%s", shade_network);
	}
}
bool __real_bluetooth_get_enabled(void);
bool __wrap_bluetooth_get_enabled(void) { return shade_headphones || __real_bluetooth_get_enabled(); }
bool __real_bluetooth_connected_device(bt_device_t *out);
bool __wrap_bluetooth_connected_device(bt_device_t *out) {
	if (!shade_headphones)
		return __real_bluetooth_connected_device(out);
	if (!out)
		return true;
	memset(out, 0, sizeof(*out));
	out->connected = true;
	snprintf(out->name, sizeof(out->name), "%s", shade_headphones);
	return true;
}
bool __real_btreceiver_is_active(void);
bool __wrap_btreceiver_is_active(void) { return shade_mode == SHADE_RECEIVER || __real_btreceiver_is_active(); }
bool __real_usbdac_is_active(void);
bool __wrap_usbdac_is_active(void) { return shade_mode == SHADE_DAC || __real_usbdac_is_active(); }

static lv_obj_t *shade_panel(void) {
	lv_obj_t *icon = find_image(lv_layer_top(), &icon_wifi);
	assert(icon);
	return lv_obj_get_parent(lv_obj_get_parent(lv_obj_get_parent(lv_obj_get_parent(icon))));
}

static int shade_y(void) { // now, not as last laid out
	lv_obj_update_layout(shade_panel());
	return lv_obj_get_y(shade_panel());
}

static lv_obj_t *shade_handle(void) {
	lv_obj_t *panel = shade_panel();
	return lv_obj_get_child(panel, (int32_t)lv_obj_get_child_count(panel) - 1);
}

static int shade_glyphs(lv_obj_t *obj) {
	int buttons = 0;
	if (lv_obj_get_width(obj) == SX_CC_BTN && lv_obj_get_height(obj) == SX_CC_BTN && lv_obj_get_child_count(obj) == 1 && lv_obj_check_type(lv_obj_get_child(obj, 0), &lv_image_class)) {
		lv_obj_t *icon = lv_obj_get_child(obj, 0);
		if (lv_obj_get_width(icon) * lv_image_get_scale(icon) / LV_SCALE_NONE != 32)
			settings_fault("a glyph of another size", "a button", "");
		buttons++;
	}
	for (uint32_t i = 0; i < lv_obj_get_child_count(obj); i++)
		buttons += shade_glyphs(lv_obj_get_child(obj, (int32_t)i));
	return buttons;
}

// The finger from `y` upwards by `up`, the card with it, and off.
static void shade_swipe(int y, int up) {
	int from = shade_y();
	input(240, y, true);
	for (int i = 1; i <= 5; i++)
		input(240, y - up * i / 5, true);
	assert(shade_y() == from - up);
	if (up > 30)
		capture(y > 600 ? "shade-swipe-below" : "shade-swipe-card");
	input(240, y - up, false);
}

static bool shade_finger(void) { // true when through
	static int step;
	static int32_t rest;
	lv_area_t area;
	int foot = lv_display_get_vertical_resolution(NULL);
	switch (step++) {
	case 0:
		fonts_set_text_size(0);
		quickpanel_open();
		return false;
	case 1: // a little: it comes back, and that was no tap beside the card
		rest = shade_y();
		lv_obj_get_coords(shade_panel(), &area);
		assert(area.y2 < foot - 100);
		shade_swipe(foot - 40, 30);
		return false;
	case 2:
		assert(quickpanel_is_open() && shade_y() == rest);
		shade_swipe(foot - 40, 100);
		return false;
	case 3:
		assert(!quickpanel_is_open());
		quickpanel_open();
		return false;
	case 4:
		lv_obj_send_event(shade_handle(), LV_EVENT_CLICKED, NULL);
		return false;
	case 5: // stretched, whole
		lv_obj_get_coords(shade_panel(), &area);
		assert(area.y2 < foot - 2);
		shade_swipe((area.y2 + foot) / 2, 100);
		return false;
	case 6:
		assert(!quickpanel_is_open());
		quickpanel_open();
		return false;
	case 7: // and down there does nothing
		input(240, foot - 200, true);
		input(240, foot - 100, true);
		assert(shade_y() == rest);
		input(240, foot - 100, false);
		return false;
	case 8: // a tap beside the card
		assert(quickpanel_is_open() && shade_y() == rest);
		input(240, foot - 100, true);
		input(240, foot - 100, false);
		return false;
	case 9:
		assert(!quickpanel_is_open());
		quickpanel_open();
		return false;
	case 10: // on the card, as before
		lv_obj_get_coords(shade_panel(), &area);
		shade_swipe(area.y1 + 200, 100);
		return false;
	default:
		assert(!quickpanel_is_open());
		return true;
	}
}

static lv_obj_t *shade_label_of(lv_obj_t *obj, quickpanel_button_t which) {
	if (lv_obj_get_child_count(obj) == 2 && lv_obj_check_type(lv_obj_get_child(obj, 1), &lv_label_class) && lv_obj_get_width(lv_obj_get_child(obj, 0)) == SX_CC_BTN)
		return lv_obj_get_user_data(lv_obj_get_child(obj, 1)) == (void *)(uintptr_t)which ? lv_obj_get_child(obj, 1) : NULL;
	for (uint32_t i = 0; i < lv_obj_get_child_count(obj); i++) {
		lv_obj_t *found = shade_label_of(lv_obj_get_child(obj, (int32_t)i), which);
		if (found)
			return found;
	}
	return NULL;
}
static lv_obj_t *shade_label(quickpanel_button_t which) { return shade_label_of(shade_panel(), which); }
static lv_obj_t *shade_circle(quickpanel_button_t which) { return lv_obj_get_child(lv_obj_get_parent(shade_label(which)), 0); }
static bool shade_faint(quickpanel_button_t which) { return lv_obj_get_style_opa(shade_label(which), 0) != LV_OPA_COVER; }
static lv_obj_t *shade_edit(void) { return lv_obj_get_child(shade_panel(), (int32_t)lv_obj_get_child_count(shade_panel()) - 2); }

static void shade_tap(lv_obj_t *obj) {
	lv_area_t area;
	lv_obj_update_layout(shade_panel());
	lv_obj_get_coords(obj, &area);
	input((area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2, true);
	input((area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2, false);
}

// The network's name and the headphones' under their circles.
static bool shade_names(void) {
	static const struct {
		const char *network, *headphones, *tag;
		bool whole;
	} NAMES[] = {{"Keenetic-7391", "WF-1000XM5", "short", true}, {"TP-Link_Archer_AX55_5GHz_Guest", "Bang & Olufsen Beoplay H95 (Anna)", "long", false}};
	static int step, size, at;
	char name[64];
	switch (step) {
	case 0:
		device_state_set_stop_after(DEVICE_STATE_STOP_AFTER_NONE);
		fonts_set_text_size(size);
		shade_network = NAMES[at].network;
		shade_headphones = NAMES[at].headphones;
		quickpanel_move_in_use(QP_BTN_BLUETOOTH, 0);
		quickpanel_move_in_use(QP_BTN_WIFI, 0);
		quickpanel_open();
		step++;
		return false;
	case 1: {
		lv_obj_t *wifi = shade_label(QP_BTN_WIFI), *bt = shade_label(QP_BTN_BLUETOOTH);
		settings_where = "shade with names";
		if (NAMES[at].whole) {
			settings_audit(shade_panel());
			assert(!strcmp(lv_label_get_text(wifi), NAMES[at].network) && !strcmp(lv_label_get_text(bt), NAMES[at].headphones));
		} else { // cut with dots, and not in the smallest letters there are
			assert(strstr(lv_label_get_text(wifi), "...") && strstr(lv_label_get_text(bt), "..."));
			assert(lv_font_get_line_height(lv_obj_get_style_text_font(wifi, 0)) > lv_font_get_line_height(&font_ui_14));
		}
		snprintf(name, sizeof(name), "shade-%d-names-%s", size, NAMES[at].tag);
		capture(name);
		shade_network = shade_headphones = NULL; // gone, with the card down
		step++;
		return false;
	}
	case 2:
		if (strcmp(lv_label_get_text(shade_label(QP_BTN_WIFI)), tr("qp_label_wifi")) != 0)
			return false;
		assert(!strcmp(lv_label_get_text(shade_label(QP_BTN_BLUETOOTH)), tr("qp_label_bluetooth")));
		quickpanel_close();
		step = 0;
		if (++at == 2) {
			at = 0;
			size++;
		}
		return size > 2;
	}
	return false;
}

// Down over the page of each mode: the brightness and the sound answer, what would
// end the mode says why it does not, and a mode that ends gives everything back.
static bool shade_over_modes(void) {
	static int step;
	static lv_obj_t *page;
	static bool eq;
	static const char *const TAG[] = {"", "dac", "transfer", "receiver"};
	char name[64];
	switch (step) {
	case 0:
		fonts_set_text_size(0);
		for (int b = QP_BTN_COUNT; b-- > 0;) // these are to be there
			if (b != QP_BTN_FADE)
				quickpanel_move_in_use((quickpanel_button_t)b, 0);
		shade_mode++;
		wifitransfer_set_enabled(shade_mode == SHADE_TRANSFER);
		page = lv_screen_active();
		assert(!quickpanel_blocked());
		input(240, 10, true); // from the status bar, as a finger does it
		for (int y = 40; y <= 400; y += 60)
			input(240, y, true);
		input(240, 400, false);
		step++;
		return false;
	case 1:
		assert(quickpanel_is_open());
		shade_tap(shade_handle());
		step++;
		return false;
	case 2:
		snprintf(name, sizeof(name), "shade-mode-%s", TAG[shade_mode]);
		capture(name);
		assert(lv_obj_is_hidden(shade_edit()));
		assert(!shade_faint(QP_BTN_EQ) && !shade_faint(QP_BTN_GAIN) && !shade_faint(QP_BTN_LINEOUT));
		assert(shade_faint(QP_BTN_AIRPLAY) && shade_faint(QP_BTN_DAC) && shade_faint(QP_BTN_SLEEP) && shade_faint(QP_BTN_DLNA));
		assert(shade_faint(QP_BTN_WIFI) == (shade_mode == SHADE_TRANSFER) && shade_faint(QP_BTN_BLUETOOTH) == (shade_mode == SHADE_RECEIVER));
		assert(shade_faint(QP_BTN_WIFI_TRANSFER) == (shade_mode != SHADE_TRANSFER));
		eq = eq_get_enabled();
		shade_tap(shade_circle(QP_BTN_EQ));
		assert(eq_get_enabled() != eq);
		// A hold is its page, and the release that ends the hold switches nothing.
		lv_obj_send_event(shade_circle(QP_BTN_EQ), LV_EVENT_LONG_PRESSED, NULL);
		lv_obj_send_event(shade_circle(QP_BTN_EQ), LV_EVENT_CLICKED, NULL);
		assert(eq_get_enabled() != eq && quickpanel_is_open() && lv_screen_active() == page);
		shade_tap(shade_circle(QP_BTN_EQ));
		assert(eq_get_enabled() == eq);
		shade_tap(shade_circle(QP_BTN_DAC));
		lv_obj_send_event(shade_circle(QP_BTN_SLEEP), LV_EVENT_LONG_PRESSED, NULL);
		lv_obj_send_event(shade_circle(QP_BTN_SLEEP), LV_EVENT_CLICKED, NULL);
		shade_tap(shade_circle(QP_BTN_AIRPLAY));
		assert(quickpanel_is_open() && lv_screen_active() == page && !airplay_get_enabled());
		step++;
		return false;
	case 3:
		snprintf(name, sizeof(name), "shade-mode-%s-refused", TAG[shade_mode]);
		capture(name);
		assert(visible_label(lv_layer_top(), tr("quickpanel_leave_the_mode_first")) || visible_label(lv_layer_sys(), tr("quickpanel_leave_the_mode_first")));
		if (shade_mode == SHADE_TRANSFER) // off from here
			shade_tap(shade_circle(QP_BTN_WIFI_TRANSFER));
		assert(!wifitransfer_get_enabled());
		if (shade_mode + 1 < SHADE_MODES) {
			quickpanel_close();
			step = 0;
			return false;
		}
		shade_mode = SHADE_NO_MODE; // ended, with the card down
		step++;
		return false;
	case 4:
		if (shade_faint(QP_BTN_DAC))
			return false;
		assert(!lv_obj_is_hidden(shade_edit()) && lv_obj_get_style_opa(shade_edit(), 0) == LV_OPA_COVER);
		shade_tap(shade_edit());
		step++;
		return false;
	case 5:
		assert(!quickpanel_is_open() && lv_screen_active() == ccsettings_screen);
		capture("shade-edit");
		return true;
	}
	return false;
}

static void shade_states(lv_timer_t *timer) {
	static int step, size = -1;
	static const char *const SLEEP[] = {"none", "timer", "track", "album"};
	static int sleep;
	char name[64];
	switch (step) {
	case 0:
		hc_setup(timer);
		step++;
		return;
	case 1:
		if (library_scan_running())
			return;
		while (quickpanel_in_use_count() < QP_SLOT_COUNT)
			quickpanel_move_in_use(quickpanel_hidden_at(0), QP_SLOT_COUNT);
		step++;
		return;
	case 2: // a new size of the text
		if (++size > 2) {
			size = 3;
			static int part;
			if (part == 0 ? !shade_finger() : part == 1 ? !shade_names() : !shade_over_modes())
				return;
			if (++part < 3)
				return;
			printf("UI_TEST_%s control centre: every button at three sizes of the text, a swipe from anywhere, names, modes, %d faults\n", settings_faults ? "FAIL" : "PASS", settings_faults);
			fflush(stdout);
			assert(!settings_faults);
			exit(0);
		}
		fonts_set_text_size(size);
		sleep = 0;
		step++;
		return;
	case 3:
		device_state_set_stop_after(DEVICE_STATE_STOP_AFTER_NONE);
		sleeptimer_start(sleep == 1 ? 90 : 0);
		if (sleep >= 2)
			device_state_set_stop_after(sleep == 2 ? DEVICE_STATE_STOP_AFTER_TRACK : DEVICE_STATE_STOP_AFTER_ALBUM);
		if (sleep == 0) // the one there is no room for takes the first place, and another stays out
			quickpanel_move_in_use(quickpanel_hidden_at(0), 0);
		musicsettings_set_gapless_enabled(sleep % 2);
		musicsettings_set_high_gain(sleep % 2);
		quickpanel_open();
		lv_timer_set_period(timer, 650);
		step++;
		return;
	case 4:
		settings_where = "shade at rest";
		settings_audit(shade_panel());
		assert(shade_glyphs(shade_panel()) >= QP_SLOT_COUNT);
		snprintf(name, sizeof(name), "shade-%d-%s-rest", size, SLEEP[sleep]);
		capture(name);
		shade_tap(shade_handle());
		step++;
		return;
	case 5: {
		lv_area_t area;
		settings_where = "shade stretched";
		settings_audit(shade_panel());
		lv_obj_get_coords(shade_panel(), &area);
		if (area.y2 >= lv_display_get_vertical_resolution(NULL))
			settings_fault("past the foot of the screen", "the card", "");
		snprintf(name, sizeof(name), "shade-%d-%s-all", size, SLEEP[sleep]);
		capture(name);
		quickpanel_close();
		step = ++sleep < (int)(sizeof(SLEEP) / sizeof(SLEEP[0])) ? 3 : 2;
		return;
	}
	}
}
