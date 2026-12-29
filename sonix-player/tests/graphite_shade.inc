// SONIX_UI_TEST_SHADE: the control centre with every button it has, at rest and
// stretched, at each size of the text, and with each caption the sleep button can
// carry -- read by the rules of the settings (settings_audit): no word broken in
// two, no line cut, nothing past the card, and the card itself on the screen. The
// glyphs are all of one size, also those that change as their button turns on.
#include "src/system/playback/sleeptimer.h"

static lv_obj_t *shade_panel(void) {
	lv_obj_t *icon = find_image(lv_layer_top(), &icon_wifi);
	assert(icon);
	return lv_obj_get_parent(lv_obj_get_parent(lv_obj_get_parent(lv_obj_get_parent(icon))));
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
			printf("UI_TEST_%s control centre: every button at three sizes of the text, %d faults\n", settings_faults ? "FAIL" : "PASS", settings_faults);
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
		lv_obj_send_event(shade_handle(), LV_EVENT_CLICKED, NULL);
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
