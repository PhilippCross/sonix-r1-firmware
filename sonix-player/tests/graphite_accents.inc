// The accent colours: every one of them offered once, told from the others, seen on the
// page and on the cards and readable under what is written on it, in both themes.
static float accents_light(lv_color_t c) {
	float out = 0;
	const float share[] = {.2126f, .7152f, .0722f};
	const uint8_t part[] = {c.red, c.green, c.blue};
	for (int i = 0; i < 3; i++) {
		float v = part[i] / 255.f;
		out += share[i] * (v <= .04045f ? v / 12.92f : powf((v + .055f) / 1.055f, 2.4f));
	}
	return out;
}
static float accents_contrast(lv_color_t a, lv_color_t b) {
	float x = accents_light(a), y = accents_light(b);
	return (LV_MAX(x, y) + .05f) / (LV_MIN(x, y) + .05f);
}

// The circles: the only box of the page with that many children.
static lv_obj_t *accents_row(lv_obj_t *root) {
	if (lv_obj_get_child_count(root) == THEME_ACCENT_COUNT + 3 && lv_obj_get_width(lv_obj_get_child(root, 0)) == SX_SWATCH)
		return root;
	for (uint32_t i = 0; i < lv_obj_get_child_count(root); i++) {
		lv_obj_t *found = accents_row(lv_obj_get_child(root, (int)i));
		if (found)
			return found;
	}
	return NULL;
}

static void accents_states(void) {
	static int step;
	static lv_obj_t *row;
	switch (step++) {
	case 0:
		gui_init_rest();
		theme_set_palette(0);
		for (int dark = 0; dark < 2; dark++) {
			theme_set_dark(dark);
			for (int i = 0; i < THEME_ACCENT_COUNT; i++) {
				theme_set_accent(i);
				const sx_palette_t *p = sx_pal();
				assert(theme_get_accent() == i && lv_color_eq(p->accent, theme_accent_preset(i)));
				assert(accents_contrast(p->accent, p->bg) >= 3 && accents_contrast(p->accent, p->surface) >= 3);
				assert(accents_contrast(p->on_accent, p->accent) >= 4 && accents_contrast(p->accent_text, p->surface) >= 4.5f);
				for (int j = 0; j < i; j++)
					assert(!lv_color_eq(theme_accent_preset(i), theme_accent_preset(j)));
			}
		}
		theme_set_accent(THEME_ACCENT_GRAPHITE);
		switch_screen(appearance_screen);
		lv_obj_update_layout(appearance_screen);
		row = accents_row(appearance_screen);
		assert(row);
		lv_obj_scroll_to_view_recursive(row, LV_ANIM_OFF);
		return;
	case 1: {
		capture("accents-dark");
		// Each circle is a colour of its own, and its name is the one shown.
		bool met[THEME_ACCENT_COUNT] = {false};
		for (int slot = 2; slot < THEME_ACCENT_COUNT + 2; slot++) {
			lv_obj_t *circle = lv_obj_get_child(row, slot);
			lv_obj_send_event(circle, LV_EVENT_CLICKED, NULL);
			int now = theme_get_accent();
			assert(now >= 0 && now < THEME_ACCENT_COUNT && !met[now] && !lv_obj_is_hidden(circle));
			met[now] = true;
			assert(lv_color_eq(lv_obj_get_style_bg_color(circle, 0), theme_accent_preset(now)) && lv_obj_get_style_border_width(circle, 0) == 3);
			assert(lv_obj_get_x(circle) + lv_obj_get_width(circle) <= lv_obj_get_width(row));
		}
		assert(dt_label(appearance_screen, tr("appearance_gray")));
		lv_obj_send_event(lv_obj_get_child(row, 11), LV_EVENT_CLICKED, NULL);
		assert(dt_label(appearance_screen, tr("appearance_sky")));
		return;
	}
	case 2:
		capture("accents-dark-sky");
		theme_set_dark(false);
		return;
	case 3:
		capture("accents-light-sky");
		// Another choice than the first is there after a restart.
		assert(config_get_int("ui", "accent", 0) == 13);
		puts("UI_TEST_PASS accents: contrast in both themes, every circle once, names");
		fflush(stdout);
		exit(0);
	}
}
