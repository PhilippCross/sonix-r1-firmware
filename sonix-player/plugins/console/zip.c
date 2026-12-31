// Games out of .zip files: one that is a game, the largest of them, in memory.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "../../src/system/image/miniz/miniz.h"
#include "../../src/system/image/miniz/tinfl_impl.inc"
#include "console.h"

#define LARGEST (16 * 1024 * 1024)

static uint32_t of4(const uint8_t *b) { return b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24; }
static uint32_t of2(const uint8_t *b) { return b[0] | (uint32_t)b[1] << 8; }

bool console_ends(const char *name, const char *const *endings) {
	const char *dot = strrchr(name, '.');
	for (int i = 0; dot && endings[i]; i++)
		if (!strcasecmp(dot, endings[i]))
			return true;
	return false;
}

bool console_zipped(const char *path, const char *const *endings, console_zipped_t *out) {
	FILE *file = fopen(path, "rbe");
	uint8_t *end = NULL, *list = NULL;
	bool found = false;
	long size = file && !fseek(file, 0, SEEK_END) ? ftell(file) : 0, from = size > 66000 ? size - 66000 : 0;
	if (size < 22 || !(end = malloc((size_t)(size - from))) || fseek(file, from, SEEK_SET) || fread(end, 1, (size_t)(size - from), file) != (size_t)(size - from))
		goto done;
	long at = size - from - 22;
	while (at >= 0 && of4(end + at) != 0x06054b50)
		at--;
	if (at < 0)
		goto done;
	uint32_t length = of4(end + at + 12), start = of4(end + at + 16), many = of2(end + at + 10);
	if (length > 4 * 1024 * 1024 || start > (uint32_t)size || length > (uint32_t)size - start || !(list = malloc(length + 1)) || fseek(file, (long)start, SEEK_SET) || fread(list, 1, length, file) != length)
		goto done;
	out->size = 0;
	for (uint32_t i = 0, p = 0; i < many && p + 46 <= length && of4(list + p) == 0x02014b50; i++) {
		const uint8_t *one = list + p;
		uint32_t name = of2(one + 28), next = p + 46 + name + of2(one + 30) + of2(one + 32), whole = of4(one + 24), method = of2(one + 10);
		char called[256];
		if (next > length)
			break;
		snprintf(called, sizeof(called), "%.*s", (int)name, (const char *)one + 46);
		if (console_ends(called, endings) && whole <= LARGEST && whole > out->size && (method == 0 || method == 8) && !(of2(one + 8) & 1)) {
			*out = (console_zipped_t){.crc = of4(one + 16), .size = whole, .packed = of4(one + 20), .at = of4(one + 42), .plain = method == 0};
			const char *dot = strrchr(called, '.');
			snprintf(out->ending, sizeof(out->ending), "%s", dot ? dot : "");
			found = true;
		}
		p = next;
	}
done:
	free(end);
	free(list);
	if (file)
		fclose(file);
	return found;
}

static char *unpacked(const char *path, const console_zipped_t *one) {
	uint8_t head[30];
	FILE *file = fopen(path, "rbe");
	char *out = NULL;
	uint8_t *in = NULL;
	if (file && !fseek(file, (long)one->at, SEEK_SET) && fread(head, 1, 30, file) == 30 && of4(head) == 0x04034b50 && !fseek(file, (long)(of2(head + 26) + of2(head + 28)), SEEK_CUR) && one->packed <= LARGEST + 65536 && (in = malloc(one->packed + 1)) && fread(in, 1, one->packed, file) == one->packed) {
		if (one->plain && one->packed == one->size) {
			out = (char *)in;
			in = NULL;
		} else if (!one->plain && (out = malloc(one->size + 1)) && tinfl_decompress_mem_to_mem(out, one->size, in, one->packed, TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF) != one->size) {
			free(out);
			out = NULL;
		}
	}
	if (out)
		out[one->size] = '\0';
	free(in);
	if (file)
		fclose(file);
	return out;
}

char *console_read(const char *game, const char *const *endings, size_t *size) {
	static const char *const ZIP[] = {".zip", NULL};
	char path[900];
	console_zipped_t one;
	snprintf(path, sizeof(path), "%s/%s", sonix_card(), game);
	if (!console_ends(game, ZIP))
		return sonix_read(path, size);
	if (!console_zipped(path, endings, &one))
		return NULL;
	*size = one.size;
	return unpacked(path, &one);
}
