#include "settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

long console_chosen(const console_setting_t *one) {
	long value = sonix_setting(one->name, one->fallback);
	return value < 0 || value > (one->many ? one->many - 1 : 1) ? one->fallback : value;
}

void console_chosen_put(const console_setting_t *one, long value) { sonix_setting_put(one->name, value); }

const char *console_side_name(int i) { return CR(C_STANDING + i); }
const char *console_lines_name(int i) { return i ? CR(C_LINES + i - 1) : "Pixel perfect"; }
const char *console_region_name(int i) { return i ? ((const char *[]){"NTSC", "PAL", "Dendy"})[i - 1] : CR(C_AUTO); }
