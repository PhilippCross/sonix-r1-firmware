#include "toast.h"

#include "src/gui/shell/icons.h"
#include "src/gui/shell/sx_toast.h"
#include "src/system/core/lang.h"

// Since 2.0 every one of these is the toast line at the bottom of the screen
// (sx_toast.h) instead of a card in the middle over a dimmed page: the same
// words, with the glyph at the start of the line, and the page untouched
// around it. The text is a translation tag, as before.

// A green and a red that read on the toast's own ground, which is the theme's.
static bool on_dark(void) { return lv_color_luminance(sx_toast_ground()) < 128; }
#define TOAST_GREEN (on_dark() ? lv_color_make(0x4a, 0xd2, 0x95) : lv_color_make(0x12, 0x74, 0x43))
#define TOAST_RED (on_dark() ? lv_color_make(0xff, 0x8a, 0x80) : lv_color_make(0xb8, 0x14, 0x1c))

void toast_init(gui_config_t *cfg) {
	(void)cfg;
	sx_toast_init();
}

void toast_success(const char *text) { sx_toast_glyph(&icon_circle_check_small, TOAST_GREEN, text ? tr(text) : ""); }

void toast_error(const char *text) { sx_toast_glyph(&icon_circle_alert_small, TOAST_RED, text ? tr(text) : ""); }

void toast_plain(const char *text) { sx_toast(text ? tr(text) : ""); }

void toast_glyph(const lv_image_dsc_t *glyph, const char *text) {
	sx_toast_glyph(glyph, TOAST_GREEN, text ? tr(text) : "");
}

void toast_busy(const char *text) { sx_toast_busy(text ? tr(text) : "", false); }

void toast_busy_end(void) { sx_toast_busy_end(); }

void toast_busy_dismissable(const char *text) { sx_toast_busy(text ? tr(text) : "", true); }

bool toast_busy_showing(void) { return sx_toast_busy_showing(); }

uint64_t toast_busy_owned(const char *text) { return sx_toast_busy_owned(text ? tr(text) : "", false); }

bool toast_busy_end_owned(uint64_t owner) { return sx_toast_busy_end_owned(owner); }
