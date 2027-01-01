#ifndef SONIX_GAMEPAD_H
#define SONIX_GAMEPAD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "src/system/plugins/screenlink.h"

// Gamepads: over Bluetooth, and the ones a USB dongle or a cable brings.
//
// The kernel makes a /dev/input node of each. It has a driver for none in particular
// (hid-generic takes them all), so a button is only its number in the pad's own list, and
// every maker counts differently. Here it becomes the place where it is on the pad:
// SCREENLINK_PAD_UP... The ones that count in a way of their own can be shown by hand
// (src/gui/bluetooth/gamepadpage.c); that is kept by the pad's model.
//
// What is held goes to whoever listens: a plugin's program that has the screen.

#define GAMEPAD_BUTTONS 17 // SCREENLINK_PAD_UP to SCREENLINK_PAD_R3: the bits' numbers

bool gamepad_is(int fd); // whether that is what the node is

// Takes in what it says until it is gone, on the caller's thread. Does not close it.
void gamepad_read(int fd, const char *node);

// Called with all that is held, on all of them, when that changes: on the pad's thread.
// One listener; once this has returned the one before is not called any more.
void gamepad_listen(void (*listener)(uint32_t held, int pads));
uint32_t gamepad_held(void);
int gamepad_count(void);
bool gamepad_name(char *out, size_t size); // of the one used last

// --- shown by hand

// While this is on, what is pressed goes nowhere but here.
void gamepad_learn(bool on);
int gamepad_learned(void); // what was pressed since the last call, 0 for nothing

// Which was pressed for each button, 0: there is none such. For the model used last.
void gamepad_keep(const int of[GAMEPAD_BUTTONS]);
void gamepad_forget(void); // as it was before that
bool gamepad_kept(void);

#ifdef HOST_BUILD
void gamepad_test(uint32_t held, int pads); // as if one said so
void gamepad_test_learned(int what);
#endif

#endif
