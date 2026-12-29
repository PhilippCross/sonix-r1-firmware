#include "wifilink.h"

#include "lvgl/lvgl.h"

#include "src/system/net/wifi.h"

#define WIFILINK_GRACE_MS 10000

bool wifilink_connected(void) {
	wifi_status_t status;
	wifi_get_status(&status);
	return status.state == WIFI_STATE_CONNECTED && status.ip[0] != '\0';
}

bool wifilink_holds(wifilink_t *link) {
	if (wifilink_connected()) {
		link->missing = false;
		return true;
	}
	wifi_status_t status;
	wifi_get_status(&status);
	if (status.state == WIFI_STATE_OFF) {
		return false; // switched off by hand: nothing to wait for
	}
	if (!link->missing) {
		link->missing = true;
		link->since = lv_tick_get();
	}
	return lv_tick_elaps(link->since) < WIFILINK_GRACE_MS;
}
