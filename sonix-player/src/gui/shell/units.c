#include "units.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "src/system/core/lang.h"

void units_number(char *out, size_t size, long value, int decimals, int flags) {
	const char *sign = value < 0 ? "-" : (value > 0 && (flags & UNITS_SIGN)) ? "+" : "";
	unsigned long magnitude = value < 0 ? 0ul - (unsigned long)value : (unsigned long)value;
	decimals = LV_CLAMP(0, decimals, 6);
	unsigned long scale = 1;
	for (int i = 0; i < decimals; i++) {
		scale *= 10;
	}
	if (decimals <= 0 || ((flags & UNITS_TRIM) && magnitude % scale == 0)) {
		snprintf(out, size, "%s%lu", sign, magnitude / scale);
		return;
	}
	char fraction[8] = "";
	unsigned long rest = magnitude % scale;
	for (int i = decimals - 1; i >= 0; i--, rest /= 10) {
		fraction[i] = (char)('0' + rest % 10);
	}
	snprintf(out, size, "%s%lu%s%s", sign, magnitude / scale, tr("decimal_mark"), fraction);
}

void units_format(char *out, size_t size, const char *unit, long value, int decimals, int flags) {
	char number[32];
	units_number(number, sizeof(number), value, decimals, flags);
	snprintf(out, size, tr(unit), number);
}

void units_label(lv_obj_t *label, const char *unit, long value, int decimals, int flags) {
	char text[48];
	units_format(text, sizeof(text), unit, value, decimals, flags);
	lv_label_set_text(label, text);
}

void units_khz(char *out, size_t size, int hz) { units_number(out, size, (hz + 50) / 100, 1, UNITS_TRIM); }

void units_rate(char *out, size_t size, int hz) { units_format(out, size, "unit_khz", (hz + 50) / 100, 1, UNITS_TRIM); }

void units_bytes(char *out, size_t size, long long bytes) {
	if (bytes >= 1073741824LL) {
		units_format(out, size, "unit_gb", (long)(bytes * 100 / 1073741824LL), 2, 0);
	} else if (bytes >= 1048576LL) {
		units_format(out, size, "unit_mb", (long)(bytes * 10 / 1048576LL), 1, 0);
	} else if (bytes >= 1024LL) {
		units_format(out, size, "unit_kb", (long)(bytes / 1024), 0, 0);
	} else {
		units_format(out, size, "unit_b", (long)bytes, 0, 0);
	}
}

void units_link(char *text, size_t size) {
	const char *mark = tr("decimal_mark");
	for (char *c = text; *c && mark[0] && !mark[1]; c++) {
		if (*c == '.' && c > text && isdigit((unsigned char)c[-1]) && isdigit((unsigned char)c[1])) {
			*c = mark[0];
		}
	}
	// "44.1 kHz" at the end becomes "%s kHz" said in the language.
	size_t length = strlen(text);
	static const char TAIL[] = " kHz";
	const size_t tail = sizeof(TAIL) - 1;
	if (length <= tail || strcmp(text + length - tail, TAIL) != 0) {
		return;
	}
	text[length - tail] = '\0';
	char *number = strrchr(text, ' ');
	number = number ? number + 1 : text;
	char rate[24], whole[48];
	snprintf(rate, sizeof(rate), "%s", number);
	snprintf(whole, sizeof(whole), tr("unit_khz"), rate);
	snprintf(number, size - (size_t)(number - text), "%s", whole);
}
