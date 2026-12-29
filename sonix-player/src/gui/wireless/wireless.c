#include "wireless.h"

#include "lvgl/lvgl.h"

#include "src/gui/wireless/airplay.h"
#include "src/gui/bluetooth/btsettings.h"
#include "src/gui/wireless/dlna.h"
#include "src/gui/shell/gridpage.h"
#include "src/gui/wireless/sonixlink.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/wireless/wifisettings.h"
#include "src/gui/wireless/wifitransfer.h"
#include "src/system/bluetooth/bluetooth.h"
#include "src/system/core/lang.h"
#include "src/system/net/wifi.h"
#include "src/system/net/wifitransfer.h"
#include "src/system/remote/airplay.h"
#include "src/system/remote/dlna.h"
#include "src/system/remote/sonixlink.h"

#include <stdio.h>

lv_obj_t *wireless_screen;
static lv_obj_t *grid;

// ---------------------------------------------------------------------------
// What each connection is doing, under its name: the network and the headphones
// by name once there is one, the rest by their switch. What is on, or
// connected, has its plate in the accent (gridpage.h, `active`).
// ---------------------------------------------------------------------------

static bool wifi_active(void) {
	wifi_status_t wifi;
	wifi_get_status(&wifi);
	return wifi.state == WIFI_STATE_CONNECTED;
}

static void wifi_description(char *text, size_t size) {
	wifi_status_t wifi;
	wifi_get_status(&wifi);
	if (wifi.state == WIFI_STATE_CONNECTED) {
		snprintf(text, size, "%s", wifi.ssid[0] ? wifi.ssid : tr("connected"));
	} else {
		snprintf(text, size, "%s", tr(wifi_get_enabled() ? "state_not_connected" : "state_off"));
	}
}

static bool bluetooth_active(void) { return bluetooth_connected_device(NULL); }

static void bluetooth_description(char *text, size_t size) {
	bt_device_t device;
	if (bluetooth_connected_device(&device)) {
		snprintf(text, size, "%s", device.name[0] ? device.name : tr("connected"));
	} else {
		snprintf(text, size, "%s", tr(bluetooth_get_enabled() ? "state_not_connected" : "state_off"));
	}
}

static void switch_description(bool on, char *text, size_t size) { snprintf(text, size, "%s", tr(on ? "on" : "state_off")); }

static void airplay_description(char *text, size_t size) { switch_description(airplay_get_enabled(), text, size); }
static void transfer_description(char *text, size_t size) { switch_description(wifitransfer_get_enabled(), text, size); }
static void sonixlink_description(char *text, size_t size) { switch_description(sonixlink_get_enabled(), text, size); }
static void dlna_description(char *text, size_t size) { switch_description(dlna_get_enabled(), text, size); }

// Called with the status bar's own look at the radios, and only while this is
// the page in front: a network that comes up, or a pair of headphones, shows
// here without the page being opened again.
void wireless_poll(void) {
	if (grid && lv_screen_active() == wireless_screen) {
		gridpage_refresh(grid);
	}
}

void wireless_init(gui_config_t *cfg) {
	const grid_entry_t entries[] = {
		{"wi_fi", &icon_menu_wifi_settings, &wifisettings_screen, NULL, wifi_description, NULL, wifi_active},
		{"bluetooth", &icon_menu_bluetooth, &btsettings_screen, NULL, bluetooth_description, NULL, bluetooth_active},
		{"airplay", &icon_menu_airplay, &airplay_screen, NULL, airplay_description, NULL, airplay_get_enabled},
		{"transfer", &icon_menu_wifi_transfer, &wifitransfer_screen, NULL, transfer_description, NULL, wifitransfer_get_enabled},
		{"sonixlink", &icon_menu_sonixlink, &sonixlink_screen, NULL, sonixlink_description, NULL, sonixlink_get_enabled},
		{"dlna", &icon_menu_dlna, &dlna_screen, NULL, dlna_description, NULL, dlna_get_enabled},
	};

	// Two columns and three rows' worth of tile, like the Music section, so a
	// tile here is exactly the size of a tile there. Six entries fill the grid
	// exactly.
	grid = gridpage_build(wireless_screen, cfg, entries, (int)(sizeof(entries) / sizeof(entries[0])), 2, 3, true);

	settingsrow_title(wireless_screen, cfg, "wireless");
}
