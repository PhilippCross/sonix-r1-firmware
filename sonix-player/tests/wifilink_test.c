// AirPlay, DLNA and SonixLink stay on through a change of access point, and go
// off at once with Wi-Fi itself.
// cc -O2 -std=gnu11 -Wall -Wextra -Werror -DLV_CONF_INCLUDE_SIMPLE -I. -Ilvgl
// tests/wifilink_test.c src/gui/wireless/wifilink.c -o /tmp/wifilink-test
#include "src/gui/wireless/wifilink.h"
#include "src/system/net/wifi.h"
#include "lvgl/lvgl.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static wifi_status_t now;
void wifi_get_status(wifi_status_t *out) { *out = now; }
static uint32_t ticks = 0xFFFFF000u; // and across the wrap of the counter
uint32_t lv_tick_get(void) { return ticks; }
uint32_t lv_tick_elaps(uint32_t since) { return ticks - since; }

static void on(void) {
	now.state = WIFI_STATE_CONNECTED;
	strcpy(now.ip, "192.168.1.5");
}

int main(void) {
	wifilink_t link = {0};
	on();
	assert(wifilink_connected() && wifilink_holds(&link));
	now.ip[0] = '\0'; // associated, no address yet
	assert(!wifilink_connected() && wifilink_holds(&link));
	ticks += 9999;
	assert(wifilink_holds(&link));
	on();
	assert(wifilink_holds(&link));
	now.ip[0] = '\0'; // the ten seconds start again
	assert(wifilink_holds(&link));
	ticks += 9999;
	assert(wifilink_holds(&link));
	ticks += 1;
	assert(!wifilink_holds(&link));
	on();
	assert(wifilink_holds(&link));
	now.state = WIFI_STATE_OFF;
	assert(!wifilink_holds(&link));
	puts("wifilink_test: ok");
	return 0;
}
