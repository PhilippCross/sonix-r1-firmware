#ifndef WIFILINK_H
#define WIFILINK_H

#include <stdbool.h>
#include <stdint.h>

// Whether there is a network, for the pages of the services that live on it
// (AirPlay, DLNA, SonixLink).
//
// One reading is not enough to switch a running service off: `wpa_cli status`
// says SCANNING while the player moves from one access point to another, or
// looks around for a better one, and is connected again a moment later.

// One reading: associated, and with an address.
bool wifilink_connected(void);

typedef struct {
	bool missing;
	uint32_t since; // lv_tick of the first reading without a network
} wifilink_t;

// The patient answer, for a service that is running: false once the network has
// been gone for ten seconds, or at once when Wi-Fi has been switched off. Asked
// at every poll of the page; `link` starts zeroed.
bool wifilink_holds(wifilink_t *link);

#endif // WIFILINK_H
