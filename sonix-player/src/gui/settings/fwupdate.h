#ifndef FWUPDATE_H
#define FWUPDATE_H

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

// The firmware update: the page behind System > Update firmware, which looks
// for a new version on the network (ota.h) and puts it on the card, and the
// update from a file that is on the card already (firmware.h). Nothing is
// looked for until the button is pressed, and nothing is installed without a
// question answered.
//
// NULL when the firmware does not say where its releases are: there is no page
// then, and the row in System updates from the card straight away.
extern lv_obj_t *fwupdate_screen;

// Before systempage_init(), whose row leads here.
void fwupdate_init(gui_config_t *cfg);

// A tap on "update from the card".
void fwupdate_from_card_cb(lv_event_t *e);

#endif /* FWUPDATE_H */
