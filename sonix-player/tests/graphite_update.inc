// SONIX_UI_TEST_UPDATE: the update page against a GitHub of our own
// (tools/releases_mock.py): looking for a version with and without Wi-Fi, with
// the server refusing, stopping halfway; the test builds asked for and not; the
// download dropping, damaged, stopped, left to itself; the question at the end;
// and what the page says in every language.
#include "src/gui/settings/fwupdate.h"
#include "src/gui/settings/systempage.h"
#include "src/system/device/ota.h"

static void update_server(const char *mode) {
	FILE *f = fopen(getenv("SONIX_UI_TEST_UPDATE_CONTROL"), "w");
	assert(f && fputs(mode, f) >= 0 && fclose(f) == 0);
}

static const char *update_file(const char *suffix) {
	static char path[1200];
	snprintf(path, sizeof(path), "%s/%s.upt%s", getenv("SONIX_SD_ROOT"), lv_display_get_vertical_resolution(NULL) == 720 ? "r3proii" : "r1", suffix);
	return path;
}

static bool update_there(const char *suffix) { return access(update_file(suffix), F_OK) == 0; }

static lv_obj_t *update_label(lv_obj_t *root, const char *text) { // the whole of a text, not its beginning, and seen
	if (lv_obj_is_hidden(root))
		return NULL;
	if (lv_obj_check_type(root, &lv_label_class) && strcmp(lv_label_get_text(root), text) == 0)
		return root;
	for (uint32_t i = 0; i < lv_obj_get_child_count(root); i++) {
		lv_obj_t *found = update_label(lv_obj_get_child(root, (int)i), text);
		if (found)
			return found;
	}
	return NULL;
}

static bool update_says(const char *tag) { return update_label(fwupdate_screen, tr(tag)) != NULL; }

static bool update_offers(const char *version) {
	char size[32], text[160];
	units_bytes(size, sizeof(size), 3 * 1024 * 1024);
	snprintf(text, sizeof(text), tr("system_update_version_size"), version, size);
	return update_label(fwupdate_screen, text) && update_says("system_update_notes");
}

static bool update_installed_only(void) {
	char text[160];
	snprintf(text, sizeof(text), tr("system_update_installed"), ota_installed_version());
	lv_obj_t *title = update_label(fwupdate_screen, text);
	return title && lv_obj_get_style_text_font(title, 0) == &font_ui_24_bold && !update_says("system_update_notes");
}

static void update_press(const char *tag) {
	lv_obj_t *label = update_label(lv_screen_active(), tr(tag));
	assert(label);
	lv_obj_scroll_to_view_recursive(label, LV_ANIM_OFF);
	qe_click(label);
}

static bool update_toast(const char *tag) { return update_label(lv_layer_top(), tr(tag)) != NULL; }

// The lines of the notes are no labels: each under the one before it.
static void update_notes_audit(void) {
	lv_obj_t *box = lv_obj_get_child(lv_obj_get_parent(lv_obj_get_parent(lv_obj_get_parent(update_label(fwupdate_screen, tr("system_update_notes"))))), 1);
	assert(lv_obj_get_child_count(box) == 7); // two headings, four items, the thanks
	int bottom = -10000;
	for (int i = 0; i < 7; i++) {
		lv_area_t a, card;
		lv_obj_get_coords(lv_obj_get_child(box, i), &a);
		lv_obj_get_coords(lv_obj_get_parent(box), &card);
		assert(a.y1 >= bottom && a.y2 > a.y1 && a.x1 >= card.x1 && a.x2 <= card.x2 && a.y2 <= card.y2);
		bottom = a.y2;
	}
}

static void update_states(lv_timer_t *timer) {
	static const char *const LANGUAGES[] = {"Russian", "Deutsch", "English", "Español", "Français", "Italiano", "Nederlands",
											"Polski", "Português BR", "Čeština", "Chinese", "Japanese"};
	static int step, waits, language;
	static char api[128];
	lv_timer_set_period(timer, 350);
#define UPDATE_WAIT(condition)   \
	if (!(condition)) {          \
		assert(++waits < 60);    \
		return;                  \
	}                            \
	waits = 0;
	switch (step) {
	case 0:
		hc_setup(timer);
		snprintf(api, sizeof(api), "%s", getenv("SONIX_OTA_API"));
		remove(update_file(""));
		break;
	case 1:
		if (library_scan_running())
			return;
		switch_screen(systempage_screen);
		break;
	case 2:
		assert(ota_available() && fwupdate_screen);
		update_press("system_update_firmware");
		break;
	case 3:
		assert(lv_screen_active() == fwupdate_screen && update_installed_only() && !ota_busy()); // nothing by itself
		settings_audit(fwupdate_screen);
		capture("installed");
		unsetenv("SONIX_OTA_API"); // GitHub itself then, and no Wi-Fi to ask it over
		update_press("system_update_check");
		break;
	case 4:
		UPDATE_WAIT(update_says("system_update_no_wifi"));
		capture("no-wifi");
		setenv("SONIX_OTA_API", api, 1);
		update_server("error");
		update_press("system_update_check");
		break;
	case 5:
		UPDATE_WAIT(update_says("system_update_check_failed"));
		assert(update_installed_only());
		update_server("late");
		update_press("system_update_check");
		break;
	case 6: // stopped, and at once back where it was; the server is still thinking
		assert(update_says("system_update_checking") && update_says("cancel"));
		capture("checking");
		update_press("cancel");
		assert(update_installed_only() && !update_says("system_update_checking"));
		update_press("system_update_check");
		break;
	case 7:
		if (!waits) {
			assert(update_toast("system_update_busy") && update_installed_only());
			capture("busy");
		}
		UPDATE_WAIT(!ota_busy());
		sx_toast_dismiss();
		assert(update_installed_only());
		update_server("ok"); // the other setting while a look is on: its answer is no longer asked for
		update_press("system_update_check");
		update_press("system_update_tests");
		update_press("system_update_tests");
		assert(update_installed_only() && !update_says("system_update_checking"));
		break;
	case 8:
		UPDATE_WAIT(!ota_busy());
		assert(update_installed_only() && update_says("system_update_check"));
		update_server("none");
		update_press("system_update_check");
		break;
	case 9:
		UPDATE_WAIT(update_says("system_update_latest"));
		assert(update_installed_only());
		capture("latest");
		update_server("ok");
		update_press("system_update_check");
		break;
	case 10: // the stable one, though a test build is newer
		UPDATE_WAIT(update_offers("9.9.0"));
		assert(update_says("system_update_download"));
		update_notes_audit();
		settings_pictures(fwupdate_screen, "found");
		update_press("system_update_tests");
		break;
	case 11: // what was found was found without them
		assert(config_get_bool("update", "test_builds", false) && update_installed_only());
		capture("tests-on");
		lv_area_t button;
		lv_obj_get_coords(lv_obj_get_parent(update_label(fwupdate_screen, tr("system_update_check"))), &button);
		assert(button.y1 > 130); // the shorter page is not left scrolled past its end
		update_press("system_update_check");
		break;
	case 12:
		UPDATE_WAIT(update_offers("9.9.1-beta1"));
		assert(update_says("system_update_no_notes"));
		capture("found-test");
		update_press("system_update_tests");
		assert(!config_get_bool("update", "test_builds", true) && update_installed_only());
		update_press("system_update_check");
		break;
	case 13: // a connection that ends halfway is taken up again
		UPDATE_WAIT(update_offers("9.9.0"));
		update_server("drop");
		update_press("system_update_download");
		break;
	case 14: {
		long done, total;
		ota_progress(&done, &total);
		UPDATE_WAIT(done > total / 4 && done < total);
		assert(update_offers("9.9.0") && update_says("cancel"));
		settings_audit(fwupdate_screen);
		capture("downloading");
		break;
	}
	case 15: {
		UPDATE_WAIT(update_says("system_update_ready"));
		struct stat st;
		assert(stat(update_file(""), &st) == 0 && st.st_size == 3 * 1024 * 1024 && !update_there(".part"));
		capture("ready");
		assert(!sx_sheet_is_open()); // nothing is installed before it is asked for
		update_press("system_update");
		break;
	}
	case 16: {
		assert(sx_sheet_is_open() && update_label(lv_layer_top(), tr("system_update_confirm")));
		capture("confirm");
		lv_obj_t *no = update_label(lv_layer_top(), tr("cancel"));
		qe_click(no);
		break;
	}
	case 17:
		assert(!sx_sheet_is_open() && update_says("system_update_ready") && update_there(""));
		update_press("system_update_from_sd"); // the same file, the same question
		break;
	case 18:
		assert(sx_sheet_is_open());
		qe_click(update_label(lv_layer_top(), tr("system_update"))); // the host only says what it would have done
		break;
	case 19: // the card has lost it meanwhile: said, and offered again
		assert(!sx_sheet_is_open() && remove(update_file("")) == 0);
		update_press("system_update");
		assert(!sx_sheet_is_open() && update_offers("9.9.0") && update_says("system_update_file_missing"));
		capture("lost");
		switch_screen(systempage_screen);
		break;
	case 20:
		switch_screen(fwupdate_screen);
		break;
	case 21:
		assert(update_offers("9.9.0") && update_says("system_update_download"));
		update_server("corrupt");
		update_press("system_update_download");
		break;
	case 22:
		UPDATE_WAIT(update_says("system_update_corrupt"));
		assert(!update_there("") && !update_there(".part") && update_offers("9.9.0"));
		capture("corrupt");
		update_server("slow");
		update_press("system_update_download");
		break;
	case 23: {
		long done;
		ota_progress(&done, NULL);
		UPDATE_WAIT(done > 200000);
		assert(update_there(".part"));
		update_press("cancel");
		assert(update_offers("9.9.0") && update_says("system_update_download"));
		break;
	}
	case 24:
		UPDATE_WAIT(!ota_busy());
		assert(!update_there("") && !update_there(".part"));
		update_press("system_update_download");
		break;
	case 25: // left to itself
		assert(ota_busy());
		switch_screen(systempage_screen);
		break;
	case 26:
		UPDATE_WAIT(update_toast("system_update_ready"));
		assert(update_there("") && lv_screen_active() == systempage_screen);
		capture("ready-elsewhere");
		sx_toast_dismiss();
		break;
	// The page in every language, in each of the ways it can stand.
	case 27:
		if (language == (int)(sizeof(LANGUAGES) / sizeof(LANGUAGES[0]))) {
			assert(!settings_faults);
			printf("UI_TEST_PASS update: every way through, %d languages, text size %d\n", language, fonts_text_size());
			fflush(stdout);
			exit(0);
		}
		switch_screen_no_history(systempage_screen);
		fonts_set_language(LANGUAGES[language]);
		assert(lang_set(LANGUAGES[language]) || strcmp(lang_current(), LANGUAGES[language]) == 0);
		fonts_refit();
		break;
	case 28:
		settings_where = "ready";
		switch_screen_no_history(fwupdate_screen);
		break;
	case 29: {
		char shot[48];
		assert(update_says("system_update_ready"));
		settings_audit(fwupdate_screen);
		snprintf(shot, sizeof(shot), "lang-%02d-ready", language);
		capture(shot);
		settings_where = "installed";
		update_press("system_update_tests"); // and the next look starts it all over
		update_press("system_update_tests");
		assert(update_installed_only() && update_there(""));
		settings_audit(fwupdate_screen);
		assert(remove(update_file("")) == 0);
		update_server("corrupt");
		update_press("system_update_check");
		break;
	}
	case 30:
		UPDATE_WAIT(update_offers("9.9.0"));
		settings_where = "found";
		update_notes_audit();
		settings_audit(fwupdate_screen);
		update_press("system_update_download");
		break;
	case 31: {
		char shot[48];
		UPDATE_WAIT(update_says("system_update_corrupt"));
		settings_where = "failed";
		settings_audit(fwupdate_screen);
		snprintf(shot, sizeof(shot), "lang-%02d-found", language);
		settings_pictures(fwupdate_screen, shot);
		update_server("ok");
		update_press("system_update_download");
		break;
	}
	case 32:
		UPDATE_WAIT(update_says("system_update_ready"));
		settings_where = "a message";
		static const char *const MESSAGES[] = {"system_update_busy", "system_update_ready", "system_update_no_space", "system_update_download_failed"};
		for (unsigned i = 0; i < sizeof(MESSAGES) / sizeof(MESSAGES[0]); i++) {
			sx_toast(tr(MESSAGES[i]));
			lv_obj_t *label = find_label(lv_layer_top(), tr(MESSAGES[i]));
			assert(label);
			settings_audit(lv_obj_get_parent(label));
		}
		sx_toast_dismiss();
		language++;
		step = 27;
		return;
	}
	step++;
#undef UPDATE_WAIT
}
