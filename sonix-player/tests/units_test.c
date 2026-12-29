// The numbers and units the interface writes, in two languages.
// cc -O2 -std=gnu11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections
// -DLV_CONF_INCLUDE_SIMPLE -I. -Ilvgl tests/units_test.c src/gui/shell/units.c
// -Wl,--gc-sections -o /tmp/units-test
#include "src/gui/shell/units.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static bool russian;
const char *tr(const char *key) {
	static const char *const TEXTS[][3] = {
		{"decimal_mark", ".", ","},		  {"unit_db", "%s dB", "%s дБ"},	{"unit_khz", "%s kHz", "%s кГц"},
		{"unit_b", "%s B", "%s Б"},		  {"unit_kb", "%s KB", "%s КБ"},	{"unit_mb", "%s MB", "%s МБ"},
		{"unit_gb", "%s GB", "%s ГБ"},
	};
	for (size_t i = 0; i < sizeof(TEXTS) / sizeof(TEXTS[0]); i++)
		if (!strcmp(key, TEXTS[i][0]))
			return TEXTS[i][1 + russian];
	return key;
}

static void is(const char *got, const char *want) {
	if (strcmp(got, want)) {
		printf("got \"%s\", want \"%s\"\n", got, want);
		assert(0);
	}
}

static void number(long value, int decimals, int flags, const char *want) {
	char text[32];
	units_number(text, sizeof(text), value, decimals, flags);
	is(text, want);
}

int main(void) {
	char text[64];
	number(0, 0, 0, "0");
	number(-3, 0, 0, "-3");
	number(0, 0, UNITS_SIGN, "0");
	number(3, 0, UNITS_SIGN, "+3");
	number(-5, 1, 0, "-0.5");
	number(105, 2, 0, "1.05");
	number(440, 1, UNITS_TRIM, "44");
	number(441, 1, UNITS_TRIM, "44.1");
	number(1, 9, 0, "0.000001"); // six decimals at the most
	units_format(text, sizeof(text), "unit_db", -65, 1, UNITS_SIGN);
	is(text, "-6.5 dB");
	units_khz(text, sizeof(text), 88200);
	is(text, "88.2");
	units_rate(text, sizeof(text), 48000);
	is(text, "48 kHz");
	strcpy(text, "LDAC 990 \xC2\xB7 96 kHz");
	units_link(text, sizeof(text));
	is(text, "LDAC 990 \xC2\xB7 96 kHz");

	russian = true;
	number(105, 2, 0, "1,05");
	units_rate(text, sizeof(text), 44100);
	is(text, "44,1 кГц");
	strcpy(text, "AAC \xC2\xB7 44.1 kHz");
	units_link(text, sizeof(text));
	is(text, "AAC \xC2\xB7 44,1 кГц");
	strcpy(text, "SBC");
	units_link(text, sizeof(text));
	is(text, "SBC");
	units_bytes(text, sizeof(text), 512);
	is(text, "512 Б");
	units_bytes(text, sizeof(text), 2048);
	is(text, "2 КБ");
	units_bytes(text, sizeof(text), 1048576LL * 3 / 2);
	is(text, "1,5 МБ");
	units_bytes(text, sizeof(text), 5LL * 1073741824LL);
	is(text, "5,00 ГБ");
	// A buffer too small is cut, never run over.
	char small[4];
	units_rate(small, sizeof(small), 192000);
	is(small, "192");
	puts("units_test: ok");
	return 0;
}
