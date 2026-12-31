// Packages about to be published, looked at by the player itself and with the key that is
// in the firmware: SONIX_UI_TEST_PLUGINS_OUT=<the folder plugin_pack.py wrote>.
//
//   - the catalog is accepted; each plugin of it has its page, is installed, passes the
//     check made before a start, and is taken off again.
static void plugins_out_states(lv_timer_t *timer) {
	static int step, waiting, at;
	static lv_obj_t *store;
	static plugin_manifest_t item;
	const pluginstore_entry_t *entry;
	char name[80], path[700], folder[600];
	switch (step) {
	case 0:
		hc_setup(timer);
		break;
	case 1:
		if (++waiting < 5 || library_scan_running())
			return;
		waiting = 0;
		storepage_open();
		store = lv_screen_active();
		break;
	case 2:
		PG_WAIT(pluginstore_state() == PLUGINSTORE_IDLE && pluginstore_count() > 0);
		capture("plugins-out");
		break;
	case 3:
		if (!(entry = pluginstore_at(at))) {
			printf("UI_TEST_PASS %d packages of %s\n", at, getenv("SONIX_UI_TEST_PLUGINS_OUT"));
			fflush(stdout);
			exit(0);
		}
		item = entry->plugin;
		pg_click(item.name);
		break;
	case 4:
		snprintf(name, sizeof(name), "plugins-out-%s", item.id);
		capture(name);
		pg_click(tr("plugins_install"));
		break;
	case 5:
		PG_WAIT(pluginstore_state() == PLUGINSTORE_IDLE);
		assert(plugins_program(item.id, path, sizeof(path), folder, sizeof(folder)) && access(path, X_OK) == 0);
		PG_WAIT(pg_shown(tr("plugins_remove")));
		snprintf(name, sizeof(name), "plugins-out-%s-installed", item.id);
		capture(name);
		sx_toast_dismiss();
		pg_click(tr("plugins_remove"));
		break;
	case 6:
		dt_press(tr("delete"));
		break;
	case 7:
		PG_WAIT(pluginstore_state() == PLUGINSTORE_IDLE && !plugins_known(item.id));
		sx_toast_dismiss();
		switch_screen_return_to(store);
		at++;
		step = 3;
		return;
	}
	step++;
}
