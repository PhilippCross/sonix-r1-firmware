#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "sonix.h"

static const char *env(const char *name) {
	const char *value = getenv(name);
	return value ? value : "";
}

const char *sonix_card(void) { return env("SONIX_CARD"); }
const char *sonix_own(void) { return env("SONIX_PLUGIN"); }
const char *sonix_data(void) { return env("SONIX_DATA"); }
const char *sonix_language(void) { return env("SONIX_LANG"); }

int sonix_language_index(void) {
	static const char *const ALL[] = SONIX_LANGUAGES;
	for (int i = 0; i < SONIX_LANGUAGES_COUNT; i++)
		if (!strcmp(sonix_language(), ALL[i]))
			return i;
	return 0;
}

int64_t sonix_now_us(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

char *sonix_read(const char *path, size_t *size) {
	struct stat st;
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return NULL;
	char *all = fstat(fd, &st) || !S_ISREG(st.st_mode) ? NULL : malloc((size_t)st.st_size + 1);
	size_t have = 0;
	while (all && have < (size_t)st.st_size) {
		ssize_t got = read(fd, all + have, (size_t)st.st_size - have);
		if (got < 0 && errno == EINTR)
			continue;
		if (got <= 0)
			break;
		have += (size_t)got;
	}
	close(fd);
	if (all)
		all[have] = '\0';
	if (size)
		*size = all ? have : 0;
	return all;
}

bool sonix_write(const char *path, const void *data, size_t size) {
	char beside[1100];
	if (snprintf(beside, sizeof(beside), "%s.new", path) >= (int)sizeof(beside))
		return false;
	int fd = open(beside, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
	if (fd < 0)
		return false;
	bool well = true;
	for (size_t done = 0; well && done < size;) {
		ssize_t put = write(fd, (const char *)data + done, size - done);
		if (put > 0)
			done += (size_t)put;
		else if (put == 0 || errno != EINTR)
			well = false;
	}
	well = well && fsync(fd) == 0;
	well = close(fd) == 0 && well;
	well = well && rename(beside, path) == 0;
	if (!well)
		unlink(beside);
	return well;
}

// ---------------------------------------------------------------------------
// settings: lines of "name value"
// ---------------------------------------------------------------------------

#define SETTINGS 64
static struct {
	char name[32];
	long value;
} settings[SETTINGS];
static int settings_count = -1;

static void settings_load(void) {
	if (settings_count >= 0)
		return;
	settings_count = 0;
	char path[800], line[128];
	snprintf(path, sizeof(path), "%s/settings", sonix_data());
	FILE *file = fopen(path, "re");
	while (file && settings_count < SETTINGS && fgets(line, sizeof(line), file))
		if (sscanf(line, "%31s %ld", settings[settings_count].name, &settings[settings_count].value) == 2)
			settings_count++;
	if (file)
		fclose(file);
}

long sonix_setting(const char *name, long fallback) {
	settings_load();
	for (int i = 0; i < settings_count; i++)
		if (!strcmp(settings[i].name, name))
			return settings[i].value;
	return fallback;
}

void sonix_setting_put(const char *name, long value) {
	settings_load();
	int i = 0;
	while (i < settings_count && strcmp(settings[i].name, name))
		i++;
	if (i == SETTINGS || (i < settings_count && settings[i].value == value))
		return;
	snprintf(settings[i].name, sizeof(settings[i].name), "%s", name);
	settings[i].value = value;
	if (i == settings_count)
		settings_count++;
	char path[800], all[SETTINGS * 56];
	size_t length = 0;
	for (i = 0; i < settings_count; i++)
		length += (size_t)snprintf(all + length, sizeof(all) - length, "%s %ld\n", settings[i].name, settings[i].value);
	snprintf(path, sizeof(path), "%s/settings", sonix_data());
	sonix_write(path, all, length);
}

void sonix_settings_were(const char *section, const char *const names[][2]) {
	if (sonix_setting("moved", 0))
		return;
	char line[256], head[48];
	bool ours = false;
	snprintf(head, sizeof(head), "[%s]", section);
	FILE *file = fopen("/usr/data/device_config.ini", "re");
	while (file && fgets(line, sizeof(line), file)) {
		char name[32];
		long value;
		if (line[0] == '[')
			ours = !strncmp(line, head, strlen(head));
		else if (ours && sscanf(line, " %31[a-z_] = %ld", name, &value) == 2)
			for (int i = 0; names[i][0]; i++)
				if (!strcmp(names[i][0], name))
					sonix_setting_put(names[i][1], value);
	}
	if (file)
		fclose(file);
	sonix_setting_put("moved", 1);
}

// ---------------------------------------------------------------------------
// the page
// ---------------------------------------------------------------------------

#define DEPTH 8
static char closing[DEPTH];
static bool some[DEPTH + 1];
static int depth;

static void quoted(const char *text) {
	putchar('"');
	for (const unsigned char *c = (const unsigned char *)text; *c; c++) {
		if (*c == '"' || *c == '\\')
			putchar('\\');
		if (*c == '\n')
			fputs("\\n", stdout);
		else if (*c < 32)
			printf("\\u%04x", *c);
		else
			putchar(*c);
	}
	putchar('"');
}

static void next(const char *key) {
	if (some[depth])
		putchar(',');
	some[depth] = true;
	if (key) {
		quoted(key);
		putchar(':');
	}
}

void page_open(const char *key, char bracket) {
	if (depth == DEPTH)
		abort();
	next(key);
	putchar(bracket);
	closing[depth++] = bracket == '{' ? '}' : ']';
	some[depth] = false;
}

void page_close(void) {
	if (depth)
		putchar(closing[--depth]);
}

void page_text(const char *key, const char *format, ...) {
	char text[4096];
	va_list list;
	va_start(list, format);
	int length = vsnprintf(text, sizeof(text), format, list);
	va_end(list);
	if (length >= (int)sizeof(text)) { // not in the middle of a letter
		length = (int)sizeof(text) - 1;
		while (length && ((unsigned char)text[length - 1] & 0xc0) == 0x80)
			length--;
		if (length)
			length--;
		text[length] = '\0';
	}
	next(key);
	quoted(text);
}

void page_number(const char *key, long value) {
	next(key);
	printf("%ld", value);
}

void page_flag(const char *key, bool value) {
	next(key);
	fputs(value ? "true" : "false", stdout);
}

int page_end(void) {
	while (depth)
		page_close();
	return fflush(stdout) ? 1 : 0;
}
