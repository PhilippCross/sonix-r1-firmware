#define _GNU_SOURCE
#include "plugins.h"

#include <ctype.h>
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "signedtext.h"
#include "src/system/core/base64.h"
#include "src/system/core/config.h"
#include "src/system/core/lang.h"
#include "src/system/core/sha256.h"
#include "src/system/core/utils.h"

#define SIGNED_MAX (64 * 1024)

typedef struct {
	char id[PLUGIN_ID_SIZE]; // "": free
	char name[64];
	plugin_kind_t kind;
	bool here, damaged;
	uint64_t checked;	   // the files as they were when they were found to be the signed ones
	plugin_manifest_t *of; // NULL while the card with it has not been seen
} slot_t;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t scan_lock = PTHREAD_MUTEX_INITIALIZER; // held while the card is read
static slot_t slots[PLUGIN_SLOTS];
static char card_root[384];
static void (*listener)(void);

static struct {
	char id[PLUGIN_ID_SIZE];
	void (*stop)(void);
} stops[4];

// ---------------------------------------------------------------------------
// plugin.signed
// ---------------------------------------------------------------------------

const char *plugins_language(void) {
	static const char *const codes[][2] = {{"Russian", "ru"}, {"English", "en"}, {"Italiano", "it"}, {"Deutsch", "de"}, {"Espa", "es"}, {"Fran", "fr"}, {"Nederlands", "nl"}, {"Polski", "pl"}, {"Portug", "pt"}, {"Chinese", "zh"}, {"Japanese", "ja"}, {"\xC4\x8C", "cs"}, {"#U010", "cs"}};
	const char *now = lang_current();
	for (size_t i = 0; now && i < sizeof(codes) / sizeof(codes[0]); i++)
		if (!strncasecmp(now, codes[i][0], strlen(codes[i][0])))
			return codes[i][1];
	return "en";
}

static bool id_ok(const char *id) {
	size_t length = strlen(id);
	return length > 0 && length < PLUGIN_ID_SIZE && id[0] != '-' && strspn(id, "abcdefghijklmnopqrstuvwxyz0123456789-") == length;
}

bool plugin_file_name_ok(const char *name) {
	size_t length = strlen(name);
	if (!length || length >= 64 || name[0] == '.')
		return false;
	for (size_t i = 0; i < length; i++)
		if (!isalnum((unsigned char)name[i]) && !strchr("._-", name[i]))
			return false;
	return true;
}

// A letter cut in two at the end of what fitted is taken off.
static void whole_letters(char *text) {
	size_t length = strlen(text), at = length;
	while (at > 0 && ((unsigned char)text[at - 1] & 0xC0) == 0x80)
		at--;
	if (!at)
		return;
	unsigned char lead = (unsigned char)text[at - 1];
	size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
	if (length - (at - 1) < need)
		text[at - 1] = '\0';
}

// A text, or one for each language: {"en": "Weather", "ru": "Погода"}.
static bool local_text(const json_doc_t *doc, int obj, const char *key, char *out, size_t size) {
	int value = json_get(doc, obj, key);
	bool found = false;
	out[0] = '\0';
	if (value >= 0 && doc->toks[value].type == JSON_OBJECT) {
		found = json_obj_str(doc, value, plugins_language(), out, size) && out[0];
		if (!found)
			found = json_obj_str(doc, value, "en", out, size) && out[0];
	} else
		found = json_str(doc, value, out, size) && out[0];
	whole_letters(out);
	return found;
}

static bool hex64(const char *text) { return strlen(text) == 64 && strspn(text, "0123456789abcdef") == 64; }

bool plugin_manifest_parse(const json_doc_t *doc, int obj, plugin_manifest_t *out) {
	memset(out, 0, sizeof(*out));
	char kind[16];
	if (json_obj_long(doc, obj, "format", 0) != 1 || !json_obj_str(doc, obj, "id", out->id, sizeof(out->id)) || !id_ok(out->id) || !json_obj_str(doc, obj, "version", out->version, sizeof(out->version)) || !isdigit((unsigned char)out->version[0]) || !local_text(doc, obj, "name", out->name, sizeof(out->name)) || !json_obj_str(doc, obj, "kind", kind, sizeof(kind)))
		return false;
	if (strcmp(kind, "pages") && strcmp(kind, "service"))
		return false;
	out->kind = kind[0] == 's' ? PLUGIN_SERVICE : PLUGIN_PAGES;
	json_obj_str(doc, obj, "needs", out->needs, sizeof(out->needs));
	json_obj_str(doc, obj, "author", out->author, sizeof(out->author));
	whole_letters(out->author);
	local_text(doc, obj, "about", out->about, sizeof(out->about));
	local_text(doc, obj, "text", out->text, sizeof(out->text));
	if (!json_obj_str(doc, obj, "entry", out->entry, sizeof(out->entry)))
		return false;

	json_obj_str(doc, obj, "screen", out->screen, sizeof(out->screen));
	out->listens = json_obj_bool(doc, obj, "listens", false);

	int track = json_get(doc, obj, "track");
	for (int i = 0; track >= 0 && i < json_len(doc, track) && out->track_items < PLUGIN_TRACK_ITEMS; i++) {
		plugin_track_item_t *line = &out->track[out->track_items];
		int one = json_at(doc, track, i);
		if (!local_text(doc, one, "title", line->title, sizeof(line->title)) || !json_obj_str(doc, one, "open", line->open, sizeof(line->open)))
			continue;
		json_obj_str(doc, one, "icon", line->icon, sizeof(line->icon));
		line->album = json_obj_bool(doc, one, "album", false);
		out->track_items++;
	}

	int files = json_get(doc, obj, "files");
	int count = json_len(doc, files);
	if (files < 0 || doc->toks[files].type != JSON_ARRAY || count < 1 || count > PLUGIN_FILES_MAX)
		return false;
	bool entry = false, screen = !out->screen[0];
	for (int i = 0; i < count; i++) {
		int one = json_at(doc, files, i);
		if (!json_obj_str(doc, one, "name", out->file[i].name, sizeof(out->file[i].name)) || !plugin_file_name_ok(out->file[i].name) || !json_obj_str(doc, one, "sha256", out->file[i].sha256, sizeof(out->file[i].sha256)) || !hex64(out->file[i].sha256))
			return false;
		entry = entry || !strcmp(out->file[i].name, out->entry);
		screen = screen || !strcmp(out->file[i].name, out->screen);
	}
	out->files = count;
	if (!entry || !screen)
		return false;

	int icon = json_get(doc, obj, "icon");
	if (icon >= 0 && doc->toks[icon].type == JSON_STRING) {
		size_t got = 0;
		uint8_t *bytes = base64_decode(doc->text + doc->toks[icon].start, (size_t)(doc->toks[icon].end - doc->toks[icon].start), PLUGIN_ICON_BYTES + 6, &got); // the length is judged before the padding is known
		out->has_icon = bytes && got == PLUGIN_ICON_BYTES;
		if (out->has_icon)
			memcpy(out->icon, bytes, PLUGIN_ICON_BYTES);
		free(bytes);
	}
	return true;
}

int plugin_version_compare(const char *a, const char *b) {
	for (int part = 0; part < 4; part++) {
		long x = strtol(a, (char **)&a, 10), y = strtol(b, (char **)&b, 10);
		if (x != y)
			return x < y ? -1 : 1;
		a += *a == '.';
		b += *b == '.';
	}
	return 0;
}

static plugin_manifest_t *manifest_read(const char *folder, const char *id) {
	char path[600];
	snprintf(path, sizeof(path), "%s/%s/plugin.signed", folder, id);
	FILE *file = fopen(path, "rb");
	if (!file)
		return NULL;
	plugin_manifest_t *manifest = NULL;
	char *data = malloc(SIGNED_MAX + 1);
	size_t length = data ? fread(data, 1, SIGNED_MAX, file) : 0;
	bool whole = data && feof(file);
	fclose(file);
	if (whole) {
		data[length] = '\0';
		const char *text = signedtext_open("plugin", data, length);
		json_doc_t doc;
		if (text && json_parse(text, &doc)) {
			manifest = malloc(sizeof(*manifest));
			if (manifest && (!plugin_manifest_parse(&doc, json_root(&doc), manifest) || strcmp(manifest->id, id))) {
				free(manifest);
				manifest = NULL;
			}
			json_free(&doc);
		}
	}
	free(data);
	if (!manifest)
		printf("plugins: %s is left alone, there is no right plugin.signed in it\n", id);
	return manifest;
}

// ---------------------------------------------------------------------------
// the places
// ---------------------------------------------------------------------------

static void slot_key(char out[16], const char *what, int slot) { snprintf(out, 16, "%s%d", what, slot + 1); }

static void slot_save(int slot) {
	char key[16];
	slot_key(key, "id", slot);
	config_set("plugins", key, slots[slot].id);
	slot_key(key, "name", slot);
	config_set("plugins", key, slots[slot].name);
	slot_key(key, "service", slot);
	config_set_bool("plugins", key, slots[slot].kind == PLUGIN_SERVICE);
}

void plugins_init(void) {
	pthread_mutex_lock(&lock);
	for (int i = 0; i < PLUGIN_SLOTS; i++) {
		slot_t *slot = &slots[i];
		char key[16], value[CONFIG_VALUE_SIZE];
		slot_key(key, "id", i);
		config_get_copy("plugins", key, "", value, sizeof(value));
		if (!id_ok(value))
			continue;
		snprintf(slot->id, sizeof(slot->id), "%s", value);
		slot_key(key, "name", i);
		config_get_copy("plugins", key, slot->id, value, sizeof(value));
		snprintf(slot->name, sizeof(slot->name), "%.63s", value);
		whole_letters(slot->name);
		slot_key(key, "service", i);
		slot->kind = config_get_bool("plugins", key, false) ? PLUGIN_SERVICE : PLUGIN_PAGES;
	}
	pthread_mutex_unlock(&lock);
}

void plugins_set_listener(void (*changed)(void)) { listener = changed; }

static void tell(void) {
	if (listener)
		listener();
}

static int slot_of(const char *id) {
	for (int i = 0; i < PLUGIN_SLOTS; i++)
		if (slots[i].id[0] && !strcmp(slots[i].id, id))
			return i;
	return -1;
}

void plugins_folder(const char *root, char *out, size_t size) { snprintf(out, size, "%s/.local/plugins", root); }

// Lock held; takes `manifest` over.
static void slot_take(plugin_manifest_t *manifest, bool *changed) {
	int at = slot_of(manifest->id);
	for (int i = 0; at < 0 && i < PLUGIN_SLOTS; i++)
		if (!slots[i].id[0])
			at = i;
	for (int i = 0; at < 0 && i < PLUGIN_SLOTS; i++)
		if (!slots[i].here) // of a card that is not in the player
			at = i;
	if (at < 0) {
		printf("plugins: no place for %s\n", manifest->id);
		free(manifest);
		return;
	}
	slot_t *slot = &slots[at];
	bool same = slot->of && !strcmp(slot->id, manifest->id) && !strcmp(slot->of->version, manifest->version);
	*changed = *changed || strcmp(slot->id, manifest->id) || strcmp(slot->name, manifest->name) || slot->kind != manifest->kind;
	free(slot->of);
	slot->of = manifest;
	snprintf(slot->id, sizeof(slot->id), "%s", manifest->id);
	snprintf(slot->name, sizeof(slot->name), "%s", manifest->name);
	slot->kind = manifest->kind;
	slot->here = true;
	if (!same)
		slot->checked = 0;
	slot->damaged = false;
}

void plugins_rescan(void) {
	char root[sizeof(card_root)], folder[512];
	pthread_mutex_lock(&scan_lock);
	pthread_mutex_lock(&lock);
	snprintf(root, sizeof(root), "%s", card_root);
	pthread_mutex_unlock(&lock);

	plugin_manifest_t *found[PLUGIN_SLOTS];
	int n = 0;
	if (root[0]) {
		plugins_folder(root, folder, sizeof(folder));
		DIR *dir = opendir(folder);
		struct dirent *entry;
		while (dir && n < PLUGIN_SLOTS && (entry = readdir(dir)))
			if (id_ok(entry->d_name) && (found[n] = manifest_read(folder, entry->d_name)))
				n++;
		if (dir)
			closedir(dir);
	}

	bool changed = false;
	pthread_mutex_lock(&lock);
	bool current = !strcmp(root, card_root); // else the card went while it was read
	for (int i = 0; current && i < PLUGIN_SLOTS; i++)
		slots[i].here = false;
	// The ones that have a place first, so a newcomer cannot be given it.
	for (int pass = 0; pass < 2; pass++)
		for (int i = 0; i < n; i++)
			if (found[i] && (!current || (slot_of(found[i]->id) >= 0) == (pass == 0))) {
				if (current)
					slot_take(found[i], &changed);
				else
					free(found[i]);
				found[i] = NULL;
			}
	for (int i = 0; changed && i < PLUGIN_SLOTS; i++)
		slot_save(i);
	pthread_mutex_unlock(&lock);
	pthread_mutex_unlock(&scan_lock);
	if (changed)
		config_save();
	tell();
}

static void *rescan_worker(void *unused) {
	(void)unused;
	thread_be_background("plugins");
	plugins_rescan();
	return NULL;
}

void plugins_set_root(const char *root) {
	pthread_mutex_lock(&lock);
	snprintf(card_root, sizeof(card_root), "%s", root ? root : "");
	for (int i = 0; i < PLUGIN_SLOTS; i++) {
		slots[i].checked = 0; // the card may have been anywhere
		slots[i].damaged = false;
	}
	pthread_mutex_unlock(&lock);
	if (!root) {
		for (size_t i = 0; i < sizeof(stops) / sizeof(stops[0]); i++)
			if (stops[i].stop)
				stops[i].stop();
	}
	// Coming, it is read on a thread of its own, the player may be starting. Going, a
	// reading that is under way is waited for, so nothing of it stays open.
	pthread_t thread;
	if (root && pthread_create(&thread, NULL, rescan_worker, NULL) == 0)
		pthread_detach(thread);
	else
		plugins_rescan();
}

bool plugins_at(int slot, plugin_t *out) {
	if (slot < 0 || slot >= PLUGIN_SLOTS)
		return false;
	pthread_mutex_lock(&lock);
	const slot_t *from = &slots[slot];
	bool taken = from->id[0] != '\0';
	if (taken && out) {
		memset(out, 0, sizeof(*out));
		snprintf(out->id, sizeof(out->id), "%s", from->id);
		snprintf(out->name, sizeof(out->name), "%s", from->name);
		if (from->of) {
			snprintf(out->version, sizeof(out->version), "%s", from->of->version);
			snprintf(out->about, sizeof(out->about), "%s", from->of->about);
			out->only_screen = !strcmp(from->of->entry, from->of->screen);
			out->track_items = from->of->track_items;
			memcpy(out->track, from->of->track, sizeof(out->track));
		}
		out->kind = from->kind;
		out->here = from->here;
		out->damaged = from->damaged;
	}
	pthread_mutex_unlock(&lock);
	return taken;
}

int plugins_slot(const char *id) {
	pthread_mutex_lock(&lock);
	int at = slot_of(id);
	pthread_mutex_unlock(&lock);
	return at;
}

bool plugins_known(const char *id) { return plugins_slot(id) >= 0; }

int plugins_count(void) {
	int n = 0;
	for (int i = 0; i < PLUGIN_SLOTS; i++)
		n += plugins_at(i, NULL);
	return n;
}

bool plugins_icon(int slot, uint8_t out[PLUGIN_ICON_BYTES]) {
	if (slot < 0 || slot >= PLUGIN_SLOTS)
		return false;
	pthread_mutex_lock(&lock);
	bool has = slots[slot].of && slots[slot].of->has_icon;
	if (has)
		memcpy(out, slots[slot].of->icon, PLUGIN_ICON_BYTES);
	pthread_mutex_unlock(&lock);
	return has;
}

void plugins_forget(const char *id) {
	pthread_mutex_lock(&lock);
	int at = slot_of(id);
	if (at >= 0) {
		free(slots[at].of);
		memset(&slots[at], 0, sizeof(slots[at]));
		slot_save(at);
	}
	pthread_mutex_unlock(&lock);
	if (at < 0)
		return;
	config_save();
	tell();
}

// ---------------------------------------------------------------------------
// running
// ---------------------------------------------------------------------------

static bool file_as_signed(const char *path, const char *sha256) {
	FILE *file = fopen(path, "rb");
	if (!file)
		return false;
	unsigned char *chunk = malloc(32 * 1024);
	sha256_ctx sha;
	sha256_init(&sha);
	size_t got = 0;
	while (chunk && (got = fread(chunk, 1, 32 * 1024, file)) > 0)
		sha256_update(&sha, chunk, got);
	bool whole = chunk && !ferror(file);
	fclose(file);
	free(chunk);
	char hex[SHA256_HEX_LEN];
	sha256_final_hex(&sha, hex);
	return whole && !strcmp(hex, sha256);
}

// The files as the card's directory tells of them; 0 when one is missing.
static uint64_t files_stamp(const char *folder, const plugin_manifest_t *manifest) {
	uint64_t stamp = 1469598103934665603ULL;
	for (int i = 0; i < manifest->files; i++) {
		char path[700];
		struct stat st;
		snprintf(path, sizeof(path), "%s/%s", folder, manifest->file[i].name);
		if (stat(path, &st) || !S_ISREG(st.st_mode))
			return 0;
		const uint64_t of[] = {(uint64_t)st.st_size, (uint64_t)st.st_mtim.tv_sec, (uint64_t)st.st_mtim.tv_nsec, (uint64_t)st.st_ino};
		for (int k = 0; k < 4; k++)
			stamp = (stamp ^ of[k]) * 1099511628211ULL;
	}
	return stamp ? stamp : 1;
}

static bool program(const char *id, bool screen, char *path, size_t size, char *folder_out, size_t folder_size) {
	plugin_manifest_t *manifest = malloc(sizeof(*manifest));
	char folder[560];
	pthread_mutex_lock(&lock);
	int at = slot_of(id);
	bool here = manifest && at >= 0 && slots[at].here && slots[at].of && card_root[0];
	uint64_t checked = here ? slots[at].checked : 0;
	if (here) {
		*manifest = *slots[at].of;
		snprintf(folder, sizeof(folder), "%s/.local/plugins/%s", card_root, id);
	}
	pthread_mutex_unlock(&lock);
	if (!here) {
		free(manifest);
		return false;
	}

	uint64_t stamp = files_stamp(folder, manifest);
	bool right = stamp != 0;
	if (right && stamp != checked)
		for (int i = 0; right && i < manifest->files; i++) {
			char file[700];
			snprintf(file, sizeof(file), "%s/%s", folder, manifest->file[i].name);
			right = file_as_signed(file, manifest->file[i].sha256);
			if (!right)
				printf("plugins: %s of %s is not the file that was signed\n", manifest->file[i].name, id);
		}

	pthread_mutex_lock(&lock);
	at = slot_of(id);
	bool same = at >= 0 && slots[at].here && slots[at].of && !strcmp(slots[at].of->version, manifest->version);
	bool told = same && slots[at].damaged != !right;
	if (same) {
		slots[at].checked = right ? stamp : 0;
		slots[at].damaged = !right;
	}
	pthread_mutex_unlock(&lock);
	if (told)
		tell();
	const char *name = screen ? manifest->screen : manifest->entry;
	if (right && same && name[0]) {
		int wrote = snprintf(path, size, "%s/%s", folder, name);
		same = wrote > 0 && (size_t)wrote < size;
		if (folder_out)
			snprintf(folder_out, folder_size, "%s", folder);
		if (access(path, X_OK)) // a card with rights of its own, ext4
			chmod(path, 0755);
	} else
		same = false;
	free(manifest);
	return right && same;
}

bool plugins_program(const char *id, char *path, size_t size, char *folder, size_t folder_size) { return program(id, false, path, size, folder, folder_size); }
bool plugins_screen_program(const char *id, char *path, size_t size, char *folder, size_t folder_size) { return program(id, true, path, size, folder, folder_size); }

bool plugins_listen(void) {
	pthread_mutex_lock(&lock);
	bool any = false;
	for (int i = 0; i < PLUGIN_SLOTS; i++)
		any = any || (slots[i].here && slots[i].of && slots[i].of->listens);
	pthread_mutex_unlock(&lock);
	return any;
}

void plugins_on_stop(const char *id, void (*stop)(void)) {
	for (size_t i = 0; i < sizeof(stops) / sizeof(stops[0]); i++)
		if (!stops[i].stop) {
			snprintf(stops[i].id, sizeof(stops[i].id), "%s", id);
			stops[i].stop = stop;
			return;
		}
}

void plugins_stop(const char *id) {
	for (size_t i = 0; i < sizeof(stops) / sizeof(stops[0]); i++)
		if (stops[i].stop && (!stops[i].id[0] || !strcmp(stops[i].id, id)))
			stops[i].stop();
}
