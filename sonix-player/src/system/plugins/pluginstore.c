#define _GNU_SOURCE
#include "pluginstore.h"

#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include "signedtext.h"
#include "src/system/core/sha256.h"
#include "src/system/core/utils.h"
#include "src/system/device/sysinfo.h"
#include "src/system/device/system.h"
#include "src/system/ebook/epub_zip.h"
#include "src/system/net/http.h"
#include "src/system/net/wifi.h"

#define RELEASE "plugins"
#define CATALOG "catalog.signed"
#define CATALOG_MAX (1024 * 1024)
#define CATALOG_ENTRIES 60
#define PACKAGE_MAX (64L * 1024 * 1024)
#define CATALOG_TIMEOUT_SECS 20
#define PACKAGE_TIMEOUT_SECS 30
// A connection that drops is taken up where it was, this many times a package.
#define RESUMES 8
#define RESUME_PAUSE_SECS 2
#define SPACE_MARGIN (4L * 1024 * 1024)

typedef struct {
	int count;
	pluginstore_entry_t *entries;
} catalog_t;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pluginstore_state_t state;
static pluginstore_result_t result;
static bool cancel_requested;
static http_stream_t *active_stream;
static long progress_done, progress_total;
static catalog_t *fresh; // read by the worker, not yet taken by the interface

static catalog_t *catalog; // the interface's
static char working_on[PLUGIN_ID_SIZE];
static pluginstore_entry_t job; // the worker's copy of what it installs

// ---------------------------------------------------------------------------
// state
// ---------------------------------------------------------------------------

static bool begin(pluginstore_state_t next, const char *id) {
	pthread_mutex_lock(&lock);
	bool ok = state == PLUGINSTORE_IDLE || state == PLUGINSTORE_FINISHED;
	if (ok) {
		state = next;
		cancel_requested = false;
		progress_done = progress_total = 0;
		snprintf(working_on, sizeof(working_on), "%s", id);
	}
	pthread_mutex_unlock(&lock);
	return ok;
}

static void finish(pluginstore_result_t how) {
	pthread_mutex_lock(&lock);
	result = cancel_requested && how != PLUGINSTORE_OK ? PLUGINSTORE_CANCELLED : how;
	state = PLUGINSTORE_FINISHED;
	active_stream = NULL;
	pthread_mutex_unlock(&lock);
}

static bool cancelled(void) {
	pthread_mutex_lock(&lock);
	bool asked = cancel_requested;
	pthread_mutex_unlock(&lock);
	return asked;
}

// The stream a cancel may wake, NULL while it is being opened or closed.
static bool stream_active(http_stream_t *stream) {
	pthread_mutex_lock(&lock);
	active_stream = stream;
	bool stop = cancel_requested;
	pthread_mutex_unlock(&lock);
	return stop;
}

void pluginstore_cancel(void) {
	pthread_mutex_lock(&lock);
	if (state == PLUGINSTORE_LOADING || state == PLUGINSTORE_INSTALLING) {
		cancel_requested = true;
		if (active_stream)
			http_stream_wake(active_stream);
	}
	pthread_mutex_unlock(&lock);
}

pluginstore_state_t pluginstore_state(void) {
	pthread_mutex_lock(&lock);
	pluginstore_state_t now = state;
	pthread_mutex_unlock(&lock);
	return now;
}

pluginstore_result_t pluginstore_result(void) {
	pthread_mutex_lock(&lock);
	pluginstore_result_t how = result;
	pthread_mutex_unlock(&lock);
	return how;
}

void pluginstore_acknowledge(void) {
	pthread_mutex_lock(&lock);
	if (state == PLUGINSTORE_FINISHED)
		state = PLUGINSTORE_IDLE;
	pthread_mutex_unlock(&lock);
}

bool pluginstore_busy(void) {
	pluginstore_state_t now = pluginstore_state();
	return now != PLUGINSTORE_IDLE && now != PLUGINSTORE_FINISHED;
}

void pluginstore_card_release(void) {
	if (pluginstore_state() == PLUGINSTORE_INSTALLING)
		pluginstore_cancel();
}

const char *pluginstore_working_on(void) { return working_on; }

int pluginstore_percent(void) {
	pthread_mutex_lock(&lock);
	int percent = progress_total > 0 ? (int)((long long)progress_done * 100 / progress_total) : 0;
	pthread_mutex_unlock(&lock);
	return percent;
}

bool pluginstore_available(void) { return sysinfo_ota_repo()[0] != '\0'; }

// ---------------------------------------------------------------------------
// the catalog
// ---------------------------------------------------------------------------

static void catalog_free(catalog_t *one) {
	if (one)
		free(one->entries);
	free(one);
}

static void catalog_take(void) {
	pthread_mutex_lock(&lock);
	if (fresh) {
		catalog_free(catalog);
		catalog = fresh;
		fresh = NULL;
	}
	pthread_mutex_unlock(&lock);
}

int pluginstore_count(void) {
	catalog_take();
	return catalog ? catalog->count : 0;
}

const pluginstore_entry_t *pluginstore_at(int index) { return index >= 0 && index < pluginstore_count() ? &catalog->entries[index] : NULL; }

const pluginstore_entry_t *pluginstore_find(const char *id) {
	for (int i = 0; i < pluginstore_count(); i++)
		if (!strcmp(catalog->entries[i].plugin.id, id))
			return &catalog->entries[i];
	return NULL;
}

bool pluginstore_newer(const plugin_t *installed) {
	const pluginstore_entry_t *entry = installed->here ? pluginstore_find(installed->id) : NULL;
	return entry && plugin_version_compare(entry->plugin.version, installed->version) > 0;
}

int pluginstore_updates(void) {
	int n = 0;
	plugin_t plugin;
	for (int i = 0; i < PLUGIN_SLOTS; i++)
		n += plugins_at(i, &plugin) && pluginstore_newer(&plugin);
	return n;
}

bool pluginstore_fits(const pluginstore_entry_t *entry) { return !entry->plugin.needs[0] || plugin_version_compare(sysinfo_os_version(), entry->plugin.needs) >= 0; }

static catalog_t *catalog_read(const char *data, size_t length) {
	const char *text = signedtext_open("catalog", data, length);
	json_doc_t doc;
	if (!text || !json_parse(text, &doc))
		return NULL;
	int root = json_root(&doc), list = json_get(&doc, root, "plugins");
	int count = json_len(&doc, list);
	catalog_t *one = json_obj_long(&doc, root, "format", 0) == 1 && list >= 0 ? calloc(1, sizeof(*one)) : NULL;
	if (one && count > 0) {
		if (count > CATALOG_ENTRIES)
			count = CATALOG_ENTRIES;
		one->entries = calloc((size_t)count, sizeof(*one->entries));
		for (int i = 0; one->entries && i < count; i++) {
			int obj = json_at(&doc, list, i);
			pluginstore_entry_t *entry = &one->entries[one->count];
			entry->size = json_obj_long(&doc, obj, "size", 0);
			entry->unpacked = json_obj_long(&doc, obj, "unpacked", 0);
			// One this firmware cannot make out is left out; the others are not to blame.
			if (json_obj_str(&doc, obj, "package", entry->package, sizeof(entry->package)) && plugin_file_name_ok(entry->package) && json_obj_str(&doc, obj, "sha256", entry->sha256, sizeof(entry->sha256)) && strlen(entry->sha256) == 64 && entry->size > 0 && entry->size <= PACKAGE_MAX && entry->unpacked > 0 && entry->unpacked <= PACKAGE_MAX && plugin_manifest_parse(&doc, json_get(&doc, obj, "plugin"), &entry->plugin))
				one->count++;
		}
	}
	json_free(&doc);
	return one;
}

static void catalog_offer(catalog_t *one) {
	pthread_mutex_lock(&lock);
	catalog_free(fresh);
	fresh = one;
	pthread_mutex_unlock(&lock);
}

// On a computer the interface tests stand a server of their own in for GitHub.
static const char *test_server(void) {
#ifdef HOST_BUILD
	return getenv("SONIX_PLUGIN_STORE");
#else
	return NULL;
#endif
}

static void address(char *out, size_t size, const char *file) {
	if (test_server())
		snprintf(out, size, "%s/%s", test_server(), file);
	else
		snprintf(out, size, "https://github.com/%s/releases/download/" RELEASE "/%s", sysinfo_ota_repo(), file);
}

static bool online(void) {
	wifi_status_t wifi;
	wifi_get_status(&wifi);
	return wifi.state == WIFI_STATE_CONNECTED || test_server();
}

// <card>/.local/plugins, made when `make`; false without a card.
static bool folder_of(char *out, size_t size, bool make) {
	const char *root = storage_sd_root();
	if (!root || !*root || !storage_card_attached())
		return false;
	char local[512];
	snprintf(local, sizeof(local), "%s/.local", root);
	plugins_folder(root, out, size);
	if (make) {
		mkdir(local, 0755);
		mkdir(out, 0755);
	}
	return access(out, F_OK) == 0;
}

static bool write_whole(const char *path, const char *data, size_t length) {
	char part[700];
	snprintf(part, sizeof(part), "%s.part", path);
	FILE *file = fopen(part, "wb");
	if (!file)
		return false;
	bool ok = fwrite(data, 1, length, file) == length && fflush(file) == 0 && fsync(fileno(file)) == 0;
	ok = fclose(file) == 0 && ok;
	if (!ok || rename(part, path)) {
		unlink(part);
		return false;
	}
	return true;
}

static void catalog_saved(const char *folder) {
	char path[600];
	snprintf(path, sizeof(path), "%s/" CATALOG, folder);
	FILE *file = fopen(path, "rb");
	char *data = file ? malloc(CATALOG_MAX + 1) : NULL;
	size_t length = data ? fread(data, 1, CATALOG_MAX, file) : 0;
	if (file)
		fclose(file);
	if (length) {
		data[length] = '\0';
		catalog_t *one = catalog_read(data, length);
		if (one)
			catalog_offer(one);
	}
	free(data);
}

static bool have_catalog; // the worker's word for it

static pluginstore_result_t do_load(void) {
	char folder[512], url[400], path[600];
	if (!have_catalog && folder_of(folder, sizeof(folder), false))
		catalog_saved(folder);
	if (!online())
		return PLUGINSTORE_NO_NETWORK;
	address(url, sizeof(url), CATALOG);
	char *body = NULL;
	size_t length = 0;
	int status = 0;
	if (!http_get_ex(url, "", false, &body, &length, CATALOG_MAX, CATALOG_TIMEOUT_SECS, &status)) {
		const char *why = http_last_error();
		printf("plugins: the catalog was not fetched (status %d%s%s)\n", status, why ? ", " : "", why ? why : "");
		return PLUGINSTORE_NOT_LOADED;
	}
	catalog_t *one = cancelled() ? NULL : catalog_read(body, length);
	pluginstore_result_t how = one ? PLUGINSTORE_OK : cancelled() ? PLUGINSTORE_CANCELLED : PLUGINSTORE_NOT_OURS;
	if (one) {
		printf("plugins: %d in the catalog\n", one->count);
		catalog_offer(one);
		have_catalog = true;
		if (folder_of(folder, sizeof(folder), true)) {
			snprintf(path, sizeof(path), "%s/" CATALOG, folder);
			write_whole(path, body, length);
		}
	}
	free(body);
	return how;
}

// ---------------------------------------------------------------------------
// files
// ---------------------------------------------------------------------------

static void remove_all(const char *path, int depth) {
	struct stat st;
	if (lstat(path, &st))
		return;
	DIR *dir = S_ISDIR(st.st_mode) && depth < 8 ? opendir(path) : NULL;
	struct dirent *entry;
	while (dir && (entry = readdir(dir))) {
		char inside[1024];
		if (strcmp(entry->d_name, ".") && strcmp(entry->d_name, "..") && snprintf(inside, sizeof(inside), "%s/%s", path, entry->d_name) < (int)sizeof(inside))
			remove_all(inside, depth + 1);
	}
	if (dir)
		closedir(dir);
	remove(path);
}

// The connection ended with `done` bytes on the card: another, from there on. The
// file is closed meanwhile, a card on its way out must not wait for a server.
static bool resume(http_stream_t *stream, FILE **file, const char *url, const char *path, long done, int *left) {
	stream_active(NULL);
	http_stream_close(stream);
	bool kept = fclose(*file) == 0;
	*file = NULL;
	while (kept && (*left)-- > 0) {
		for (int i = 0; i < RESUME_PAUSE_SECS; i++) {
			if (cancelled())
				return false;
			sleep(1);
		}
		if (http_stream_resume(stream, url, done, PACKAGE_TIMEOUT_SECS)) {
			*file = cancelled() ? NULL : fopen(path, "r+b");
			if (*file && fseek(*file, 0, SEEK_END) == 0 && ftell(*file) == done) {
				stream_active(stream);
				return true;
			}
			if (*file)
				fclose(*file);
			*file = NULL;
			http_stream_close(stream);
			return false;
		}
	}
	return false;
}

static pluginstore_result_t download(const char *path) {
	char url[400];
	address(url, sizeof(url), job.package);
	http_stream_t stream;
	memset(&stream, 0, sizeof(stream));
	stream.fd = -1;
	if (!http_stream_open(&stream, url, PACKAGE_TIMEOUT_SECS)) {
		const char *why = http_last_error();
		printf("plugins: %s was not fetched%s%s\n", job.package, why ? ": " : "", why ? why : "");
		return PLUGINSTORE_NOT_LOADED;
	}
	bool stop = stream_active(&stream), open = true;
	FILE *file = stop ? NULL : fopen(path, "wb");
	unsigned char *chunk = malloc(32 * 1024);
	pluginstore_result_t how = file && chunk ? PLUGINSTORE_OK : PLUGINSTORE_NOT_WRITTEN;
	if (how == PLUGINSTORE_OK && stream.content_length > 0 && stream.content_length != job.size)
		how = PLUGINSTORE_NOT_OURS;
	sha256_ctx sha;
	sha256_init(&sha);
	long done = 0;
	int resumes = RESUMES;
	while (how == PLUGINSTORE_OK && !stop && done < job.size) {
		long want = job.size - done;
		int got = http_stream_read(&stream, chunk, want < 32 * 1024 ? (int)want : 32 * 1024);
		if (got <= 0) {
			open = resume(&stream, &file, url, path, done, &resumes);
			if (!open)
				how = PLUGINSTORE_NOT_LOADED;
			stop = cancelled();
			continue;
		}
		if (fwrite(chunk, 1, (size_t)got, file) != (size_t)got) {
			how = PLUGINSTORE_NOT_WRITTEN;
			break;
		}
		sha256_update(&sha, chunk, (size_t)got);
		done += got;
		pthread_mutex_lock(&lock);
		progress_done = done;
		stop = cancel_requested;
		pthread_mutex_unlock(&lock);
	}
	stream_active(NULL);
	if (open)
		http_stream_close(&stream);
	if (file && fclose(file) && how == PLUGINSTORE_OK)
		how = PLUGINSTORE_NOT_WRITTEN;
	free(chunk);
	if (stop)
		return PLUGINSTORE_CANCELLED;
	char hex[SHA256_HEX_LEN];
	sha256_final_hex(&sha, hex);
	if (how == PLUGINSTORE_OK && strcmp(hex, job.sha256)) {
		printf("plugins: %s is not the package the catalog speaks of\n", job.package);
		how = PLUGINSTORE_NOT_OURS;
	}
	return how;
}

typedef struct {
	FILE *file;
	sha256_ctx sha;
	bool written;
} unpacked_t;

static bool unpack_write(void *user, const void *data, size_t length) {
	unpacked_t *to = user;
	sha256_update(&to->sha, data, length);
	to->written = fwrite(data, 1, length, to->file) == length;
	return to->written && !cancelled();
}

// The files plugin.signed names, each checked as it comes out; anything else in
// the package stays there.
static pluginstore_result_t unpack(const char *package, const char *folder) {
	epub_arena_t arena;
	epub_zip_t zip;
	arena_init(&arena, "plugin package", 16 * 1024);
	if (!epub_zip_open(&zip, package, &arena)) {
		arena_destroy(&arena);
		return PLUGINSTORE_NOT_OURS;
	}
	pluginstore_result_t how = PLUGINSTORE_NOT_OURS;
	uint32_t length = 0;
	char *data = epub_zip_extract(&zip, epub_zip_find(&zip, "plugin.signed"), &arena, 64 * 1024, &length);
	const char *text = data ? signedtext_open("plugin", data, length) : NULL;
	plugin_manifest_t *manifest = malloc(sizeof(*manifest));
	json_doc_t doc;
	bool right = false;
	if (text && manifest && json_parse(text, &doc)) {
		right = plugin_manifest_parse(&doc, json_root(&doc), manifest) && !strcmp(manifest->id, job.plugin.id) && !strcmp(manifest->version, job.plugin.version);
		json_free(&doc);
	}
	if (right) {
		how = mkdir(folder, 0755) == 0 ? PLUGINSTORE_OK : PLUGINSTORE_NOT_WRITTEN;
		char path[700];
		for (int i = 0; how == PLUGINSTORE_OK && i < manifest->files; i++) {
			snprintf(path, sizeof(path), "%s/%s", folder, manifest->file[i].name);
			unpacked_t to = {.file = fopen(path, "wb"), .written = true};
			sha256_init(&to.sha);
			bool ok = to.file && epub_zip_extract_to(&zip, epub_zip_find(&zip, manifest->file[i].name), PACKAGE_MAX, unpack_write, &to);
			if (to.file) {
				to.written = fflush(to.file) == 0 && fsync(fileno(to.file)) == 0 && to.written;
				to.written = fclose(to.file) == 0 && to.written;
			}
			char hex[SHA256_HEX_LEN];
			sha256_final_hex(&to.sha, hex);
			if (cancelled())
				how = PLUGINSTORE_CANCELLED;
			else if (!to.file || !to.written)
				how = PLUGINSTORE_NOT_WRITTEN;
			else if (!ok || strcmp(hex, manifest->file[i].sha256))
				how = PLUGINSTORE_NOT_OURS;
			else
				chmod(path, 0755);
		}
		snprintf(path, sizeof(path), "%s/plugin.signed", folder);
		if (how == PLUGINSTORE_OK && !write_whole(path, data, length))
			how = PLUGINSTORE_NOT_WRITTEN;
	}
	free(manifest);
	epub_zip_close(&zip);
	arena_destroy(&arena);
	return how;
}

static pluginstore_result_t do_install(void) {
	char folder[512], fresh_dir[560], package[600], unpacked[600], place[560], old[560];
	if (!folder_of(folder, sizeof(folder), true) || !storage_sd_writable())
		return PLUGINSTORE_NO_CARD;
	if (!online())
		return PLUGINSTORE_NO_NETWORK;
	struct statvfs space;
	if (statvfs(folder, &space) == 0) {
		unsigned long long unit = space.f_frsize ? space.f_frsize : space.f_bsize;
		if ((unsigned long long)space.f_bavail * unit < (unsigned long long)job.size + (unsigned long long)job.unpacked + SPACE_MARGIN)
			return PLUGINSTORE_NO_SPACE;
	}
	// Made beside the plugins and only then put among them: what stands there is whole.
	snprintf(fresh_dir, sizeof(fresh_dir), "%s/.new", folder);
	snprintf(package, sizeof(package), "%s/package.zip", fresh_dir);
	snprintf(unpacked, sizeof(unpacked), "%s/%s", fresh_dir, job.plugin.id);
	snprintf(place, sizeof(place), "%s/%s", folder, job.plugin.id);
	snprintf(old, sizeof(old), "%s/.old", folder);
	remove_all(fresh_dir, 0);
	if (mkdir(fresh_dir, 0755))
		return PLUGINSTORE_NOT_WRITTEN;
	pluginstore_result_t how = download(package);
	if (how == PLUGINSTORE_OK)
		how = unpack(package, unpacked);
	if (how == PLUGINSTORE_OK) {
		plugins_stop(job.plugin.id);
		remove_all(old, 0);
		bool had = access(place, F_OK) == 0;
		if (had && rename(place, old))
			how = PLUGINSTORE_NOT_WRITTEN;
		else if (rename(unpacked, place)) {
			how = PLUGINSTORE_NOT_WRITTEN;
			if (had)
				rename(old, place);
		}
		remove_all(old, 0);
		sync();
	}
	remove_all(fresh_dir, 0);
	if (how == PLUGINSTORE_OK) {
		printf("plugins: %s %s installed\n", job.plugin.id, job.plugin.version);
		plugins_rescan();
	}
	return how;
}

static pluginstore_result_t do_remove(void) {
	char folder[512], path[600];
	plugin_t plugin;
	bool here = plugins_at(plugins_slot(job.plugin.id), &plugin) && plugin.here, listened = plugins_listen();
	plugins_stop(job.plugin.id);
	if (here) {
		if (!folder_of(folder, sizeof(folder), false) || !storage_sd_writable())
			return PLUGINSTORE_NO_CARD;
		snprintf(path, sizeof(path), "%s/%s", folder, job.plugin.id);
		remove_all(path, 0);
		if (access(path, F_OK) == 0)
			return PLUGINSTORE_NOT_WRITTEN;
		snprintf(path, sizeof(path), "%s/.local/plugin-data/%s", storage_sd_root(), job.plugin.id);
		remove_all(path, 0);
	}
	plugins_forget(job.plugin.id);
	if (here && listened && !plugins_listen()) { // nobody is left who asked for it
		snprintf(path, sizeof(path), "%s/.local/listens", storage_sd_root());
		remove_all(path, 0);
	}
	sync();
	return PLUGINSTORE_OK;
}

// ---------------------------------------------------------------------------
// the worker
// ---------------------------------------------------------------------------

static void *worker(void *user) {
	pluginstore_state_t what = (pluginstore_state_t)(intptr_t)user;
	thread_be_background("plugins");
	finish(what == PLUGINSTORE_LOADING ? do_load() : what == PLUGINSTORE_INSTALLING ? do_install() : do_remove());
	return NULL;
}

static bool start(pluginstore_state_t what) {
	pthread_t thread;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_attr_setstacksize(&attr, 256 * 1024);
	if (pthread_create(&thread, &attr, worker, (void *)(intptr_t)what))
		finish(PLUGINSTORE_NOT_LOADED);
	pthread_attr_destroy(&attr);
	return true;
}

bool pluginstore_load(void) { return begin(PLUGINSTORE_LOADING, "") && start(PLUGINSTORE_LOADING); }

bool pluginstore_install(const char *id) {
	const pluginstore_entry_t *entry = pluginstore_find(id);
	if (!entry || !begin(PLUGINSTORE_INSTALLING, id))
		return false;
	job = *entry;
	progress_total = job.size;
	return start(PLUGINSTORE_INSTALLING);
}

bool pluginstore_remove(const char *id) {
	if (!begin(PLUGINSTORE_REMOVING, id))
		return false;
	memset(&job, 0, sizeof(job));
	snprintf(job.plugin.id, sizeof(job.plugin.id), "%s", id);
	return start(PLUGINSTORE_REMOVING);
}
