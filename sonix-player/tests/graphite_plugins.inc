// Plugins: SONIX_UI_TEST_PLUGINS=1, with the project's page played by tools/plugins_mock.py
//
//   - the page of plugins has a tile of its own on the home screen;
//   - what the page offers, one of them for a newer firmware than this;
//   - an installation is called off and leaves nothing; a connection that drops is taken
//     up again; a package that is not the one of the catalog is not installed;
//   - a tile on the home screen, for as long as the plugin is there and the card is out;
//   - the pages the plugin itself says: text, lines, a field, music, a server's answer,
//     and what is shown when it says nothing or nonsense;
//   - Spotify's engine puts Spotify among the services;
//   - a catalog signed by someone else changes nothing;
//   - an update keeps the plugin's data and none of the old files;
//   - a file changed on the card stops the plugin until it is installed again;
//   - taken off, it is gone from the card, the home screen and the list.
#include "src/gui/plugins/plugintile.h"
#include "src/gui/plugins/storepage.h"
#include "src/system/plugins/pluginrun.h"
#include "src/system/plugins/pluginstore.h"

static void pg_mode(const char *mode) {
	FILE *file = fopen(getenv("SONIX_UI_TEST_PLUGINS_CONTROL"), "w");
	assert(file && fprintf(file, "%s\n", mode) > 0 && !fclose(file));
}

static bool pg_there(const char *name) { // in the folder of plugins on the card
	char path[700];
	snprintf(path, sizeof(path), "%s/.local/%s", getenv("SONIX_SD_ROOT"), name);
	return access(path, F_OK) == 0;
}

static lv_obj_t *pg_pressable(const char *text) { // the row, the pill or the card with this text
	lv_obj_t *label = dt_label(lv_screen_active(), text);
	if (!label)
		printf("plugins: no \"%s\" on the page\n", text);
	assert(label);
	lv_obj_t *at = label;
	while (at && !lv_obj_is_clickable(at))
		at = lv_obj_get_parent(at);
	assert(at && at != lv_screen_active());
	return at;
}
static void pg_click(const char *text) { lv_obj_send_event(pg_pressable(text), LV_EVENT_CLICKED, NULL); }
static bool pg_shown(const char *text) { return dt_label(lv_screen_active(), text) != NULL; }
static bool pg_toast(const char *text) { return dt_label(lv_layer_top(), text) || dt_label(lv_layer_sys(), text); }
static void pg_top(void) { // of the list in front, for a picture
	lv_obj_t *at = lv_screen_active();
	for (uint32_t i = 0; i < lv_obj_get_child_count(at); i++)
		if (lv_obj_is_scrollable(lv_obj_get_child(at, (int)i)))
			lv_obj_scroll_to_y(lv_obj_get_child(at, (int)i), 0, LV_ANIM_OFF);
}
static int pg_home_place(home_item_t item) {
	for (int i = 0; i < main_menu_count(); i++)
		if (main_menu_at(i) == item)
			return i;
	return -1;
}

#define PG_WAIT(what) \
	do { \
		if (!(what)) { \
			if (++waiting == 110) { \
				printf("plugins: step %d waits for %s\n", step, #what); \
				capture("plugins-stuck"); \
			} \
			assert(waiting < 112); \
			return; \
		} \
		waiting = 0; \
	} while (0)

static void plugins_states(lv_timer_t *timer) {
	static int step, waiting, tiles;
	static lv_obj_t *store, *page, *own;
	device_state_t state;
	plugin_t plugin;
	switch (step) {
	case 0:
		hc_setup(timer);
		assert(pg_home_place(HOME_PLUGINS) >= 0 && !plugins_count());
		main_menu_turn_to(HOME_PLUGINS);
		break;
	case 1:
		if (++waiting < 5 || library_scan_running())
			return;
		waiting = 0;
		capture("plugins-home-tile");
		storepage_open();
		store = lv_screen_active();
		break;
	case 2:
		PG_WAIT(pg_shown("Обзор карты"));
		assert(pluginstore_count() == 3 && pg_shown("Spotify") && pg_shown("Из будущего") && pg_shown("ДОСТУПНЫЕ") && !pg_shown("УСТАНОВЛЕННЫЕ"));
		break;
	case 3:
		capture("plugins-store");
		pg_click("Из будущего");
		assert(lv_screen_active() != store);
		page = lv_screen_active();
		break;
	case 4:
		capture("plugins-too-new");
		assert(!pg_shown(tr("plugins_install")) && !pg_shown(tr("plugins_remove")));
		back_btn_cb(NULL);
		break;
	case 5:
		assert(lv_screen_active() == store);
		pg_click("Обзор карты");
		break;
	case 6: // called off halfway
		capture("plugins-one");
		assert(lv_screen_active() == page && pg_shown("Обзор карты"));
		pg_mode("slow");
		pg_click(tr("plugins_install"));
		assert(pg_shown(tr("cancel")));
		break;
	case 7:
		PG_WAIT(pluginstore_percent() >= 20);
		capture("plugins-installing");
		pg_click(tr("cancel"));
		break;
	case 8:
		PG_WAIT(pluginstore_state() == PLUGINSTORE_IDLE);
		assert(pg_shown(tr("plugins_install")) && !pg_there("plugins/probe") && !pg_there("plugins/.new"));
		pg_mode("corrupt");
		pg_click(tr("plugins_install"));
		break;
	case 9:
		PG_WAIT(pluginstore_state() == PLUGINSTORE_IDLE);
		assert(pg_toast(tr("plugins_not_ours")) && !pg_there("plugins/probe") && !plugins_count());
		capture("plugins-not-ours");
		sx_toast_dismiss();
		pg_mode("drop"); // the rest of it comes with another connection
		pg_click(tr("plugins_install"));
		break;
	case 10:
		PG_WAIT(pluginstore_state() == PLUGINSTORE_IDLE);
		assert(plugins_count() == 1 && pg_there("plugins/probe/run.sh") && pg_there("plugins/probe/plugin.signed") && !pg_there("plugins/.new"));
		PG_WAIT(pg_shown(tr("plugins_open")));
		pg_mode("ok");
		break;
	case 11:
		capture("plugins-installed");
		sx_toast_dismiss();
		assert(!main_menu_contains(HOME_PLUGIN_1) && main_menu_available(HOME_PLUGIN_1) && !strcmp(main_menu_tag(HOME_PLUGIN_1), "Обзор карты"));
		tiles = main_menu_count();
		pg_click(tr("plugins_home_tile"));
		assert(main_menu_contains(HOME_PLUGIN_1) && main_menu_count() == tiles + 1);
		switch_screen_no_history(main_menu_screen);
		main_menu_turn_to(HOME_PLUGIN_1);
		break;
	case 12:
		if (++waiting < 5) // the row comes to rest
			return;
		waiting = 0;
		capture("plugins-own-tile");
		pg_click("Обзор карты");
		assert(lv_screen_active() != main_menu_screen);
		own = lv_screen_active();
		break;
	case 13:
		PG_WAIT(pg_shown("Папки"));
		capture("plugins-page");
		assert(pg_there("plugin-data/probe/seen"));
		pg_click("Папки");
		break;
	case 14:
		PG_WAIT(pg_shown("Graphite"));
		capture("plugins-page-list");
		pg_click("Graphite");
		break;
	case 15:
		PG_WAIT(pg_shown("Слушать всё"));
		back_btn_cb(NULL);
		assert(lv_screen_active() == own && pg_shown("Graphite") && !pg_shown("Слушать всё")); // one page up, not away
		back_btn_cb(NULL);
		assert(pg_shown("Папки"));
		pg_click("Спросить сервер");
		break;
	case 16:
		PG_WAIT(pg_shown("200: привет"));
		back_btn_cb(NULL);
		pg_click("Спросить молчащий");
		break;
	case 17:
		PG_WAIT(pg_shown(tr("plugins_no_answer")));
		capture("plugins-page-silent");
		back_btn_cb(NULL);
		pg_click("Сказать чепуху");
		break;
	case 18:
		PG_WAIT(pg_shown(tr("plugins_page_failed")));
		back_btn_cb(NULL);
		pg_click("Упасть");
		break;
	case 19:
		PG_WAIT(pg_shown(tr("plugins_page_failed")));
		back_btn_cb(NULL);
		pg_click("Никогда не ответить");
		break;
	case 20: // not waited for any longer
		if (++waiting < 4)
			return;
		waiting = 0;
		capture("plugins-page-waits");
		back_btn_cb(NULL);
		assert(pg_shown("Папки"));
		pg_click("Скажите что-нибудь");
		assert(lv_screen_active() != own);
		break;
	case 21:
		lv_textarea_set_text(find_field(lv_screen_active()), "Привет, \"плеер\"");
		capture("plugins-page-field");
		assert(keyboard_shown_on(lv_screen_active()));
		lv_obj_send_event(lv_obj_get_parent(find_search_key(lv_screen_active())), LV_EVENT_CLICKED, NULL);
		break;
	case 22:
		PG_WAIT(pg_shown("«Привет, \"плеер\"»"));
		assert(lv_screen_active() == own && pg_toast("Услышала"));
		capture("plugins-page-heard");
		sx_toast_dismiss();
		back_btn_cb(NULL);
		pg_click("Слушать пустоту");
		assert(pg_toast(tr("plugins_nothing_to_play")) && !player_sheet_is_open());
		sx_toast_dismiss();
		pg_click("Слушать Graphite");
		break;
	case 23:
		device_state_get(&state);
		PG_WAIT(player_sheet_is_open() && strstr(state.current_file, "/Graphite/"));
		player_sheet_close(false);
		break;
	case 24:
		PG_WAIT(!player_sheet_is_open());
		audio_pause();
		back_btn_cb(NULL); // from the first page: away from the plugin
		assert(lv_screen_active() != own);
		break;
	case 25: // the service: its page was in the firmware all along
		assert(!main_menu_available(HOME_SPOTIFY));
		storepage_open_plugin("spotify");
		pg_click(tr("plugins_install"));
		break;
	case 26:
		PG_WAIT(pluginstore_state() == PLUGINSTORE_IDLE && plugins_known("spotify"));
		PG_WAIT(main_menu_available(HOME_SPOTIFY));
		assert(!main_menu_available((home_item_t)(HOME_PLUGIN_1 + 1)));
		sx_toast_dismiss();
		switch_screen_no_history(streaming_screen);
		assert(pg_shown("Spotify"));
		break;
	case 27:
		capture("plugins-streaming");
		pg_click("Spotify");
		assert(lv_screen_active() != streaming_screen);
		pg_mode("forged");
		storepage_open();
		break;
	case 28:
		if (++waiting < 3)
			return;
		waiting = 0;
		assert(pg_shown("1.0.0"));
		assert(pluginstore_load());
		storepage_plugins_changed();
		break;
	case 29: // still what the card remembers
		PG_WAIT(pluginstore_state() == PLUGINSTORE_FINISHED);
		assert(pluginstore_result() == PLUGINSTORE_NOT_OURS && pluginstore_count() == 3 && !pluginstore_updates());
		break;
	case 30:
		pluginstore_acknowledge();
		pg_mode("newer");
		assert(pluginstore_load());
		break;
	case 31:
		PG_WAIT(pluginstore_state() == PLUGINSTORE_FINISHED);
		assert(pluginstore_updates() == 1);
		pluginstore_acknowledge();
		storepage_plugins_changed();
		break;
	case 32: {
		char text[128];
		storepage_description(text, sizeof(text));
		assert(!strcmp(text, "Обновлений: 1") && pg_shown(tr("plugins_newer")));
		pg_top();
		capture("plugins-update");
		pg_click("Обзор карты");
		break;
	}
	case 33:
		capture("plugins-update-one");
		assert(pg_shown(tr("plugins_open")));
		pg_click("Обновить до 1.1.0");
		break;
	case 34:
		PG_WAIT(pluginstore_state() == PLUGINSTORE_IDLE && !pg_there("plugins/.old"));
		assert(pg_there("plugins/probe/notes-1.1.0.txt") && !pg_there("plugins/probe/notes-1.0.0.txt") && pg_there("plugin-data/probe/seen"));
		assert(plugins_at(0, &plugin) && !strcmp(plugin.version, "1.1.0"));
		sx_toast_dismiss();
		{ // somebody's hand in the file: it still says the same
			char path[700];
			snprintf(path, sizeof(path), "%s/.local/plugins/probe/run.sh", getenv("SONIX_SD_ROOT"));
			FILE *file = fopen(path, "a");
			assert(file && fputs("# more\n", file) >= 0 && !fclose(file));
		}
		PG_WAIT(pg_shown(tr("plugins_open")));
		break;
	case 35:
		pg_click(tr("plugins_open"));
		assert(lv_screen_active() == own);
		lv_obj_send_event(own, LV_EVENT_SCREEN_LOADED, NULL);
		break;
	case 36: // the page that was there stays, the next one is not to be had
		pg_click("Папки");
		break;
	case 37:
		PG_WAIT(pg_shown(tr("plugins_damaged")));
		capture("plugins-damaged");
		pg_click(tr("plugins"));
		break;
	case 38:
		assert(lv_screen_active() == page && pg_shown(tr("plugins_reinstall")));
		capture("plugins-damaged-one");
		pg_click(tr("plugins_reinstall"));
		break;
	case 39:
		PG_WAIT(pluginstore_state() == PLUGINSTORE_IDLE);
		PG_WAIT(pg_shown(tr("plugins_open")));
		assert(plugins_at(0, &plugin) && !plugin.damaged);
		sx_toast_dismiss();
		plugins_set_root(NULL); // the card is taken out
		break;
	case 40:
		PG_WAIT(!pg_shown(tr("plugins_open")));
		assert(plugins_known("probe") && plugins_at(0, &plugin) && !plugin.here);
		assert(main_menu_contains(HOME_PLUGIN_1) && !strcmp(main_menu_tag(HOME_PLUGIN_1), "Обзор карты"));
		capture("plugins-no-card");
		plugins_set_root(getenv("SONIX_SD_ROOT"));
		break;
	case 41:
		PG_WAIT(pg_shown(tr("plugins_open")));
		pg_click(tr("plugins_remove"));
		break;
	case 42:
		capture("plugins-remove");
		dt_press(tr("delete"));
		break;
	case 43:
		PG_WAIT(pluginstore_state() == PLUGINSTORE_IDLE && !plugins_known("probe"));
		assert(!pg_there("plugins/probe") && !pg_there("plugin-data/probe") && !main_menu_contains(HOME_PLUGIN_1) && main_menu_count() == tiles);
		assert(pg_shown(tr("plugins_install"))); // it can be had again
		sx_toast_dismiss();
		assert(pluginstore_remove("spotify"));
		break;
	case 44:
		PG_WAIT(pluginstore_state() == PLUGINSTORE_FINISHED && !main_menu_available(HOME_SPOTIFY));
		pluginstore_acknowledge();
		switch_screen_no_history(streaming_screen);
		assert(!pg_shown("Spotify") && !plugins_count());
		printf("UI_TEST_PASS plugins\n");
		exit(0);
	}
	step++;
}
