#ifndef UNITS_H
#define UNITS_H

#include <stddef.h>

#include "lvgl/lvgl.h"

// Numbers with their units, in the listener's language: "+4.5 dB" is "+4,5 дБ"
// in Russian. The units are texts of the language files (unit_db is "%s dB"),
// and so is the mark between the whole and the fraction (decimal_mark).
//
// Everything is integers scaled by a power of ten: 45 with one decimal is 4.5.

#define UNITS_SIGN 1 // "+4.5": the plus is written out, a zero carries none
#define UNITS_TRIM 2 // "6" rather than "6.0" when the fraction is nothing

// The number alone.
void units_number(char *out, size_t size, long value, int decimals, int flags);

// The number in its unit; `unit` is the tag, one with a "%s" in it.
void units_format(char *out, size_t size, const char *unit, long value, int decimals, int flags);
void units_label(lv_obj_t *label, const char *unit, long value, int decimals, int flags);

// A sample rate, in kHz: "44.1" or "96" alone, "44.1 kHz" with the unit.
void units_khz(char *out, size_t size, int hz);
void units_rate(char *out, size_t size, int hz);

// A size: "820 KB", "12.3 MB", "1.25 GB".
void units_bytes(char *out, size_t size, long long bytes);

// What the Bluetooth stack says of its link ("LDAC 990 · 44.1 kHz"), in place.
void units_link(char *text, size_t size);

#endif // UNITS_H
