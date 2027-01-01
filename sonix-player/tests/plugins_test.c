// Built and run by plugins_test.py: signatures, manifests, the installation and the
// running of plugins (src/system/plugins), on packages tools/plugin_pack.py made.
// The network is a folder here; the interface test goes over a real connection.
#include "src/system/core/config.h"
#include "src/system/core/logging.h"
#include "src/system/core/utils.h"
#include "src/system/device/sysinfo.h"
#include "src/system/device/system.h"
#include "src/system/net/crypto.h"
#include "src/system/net/http.h"
#include "src/system/net/wifi.h"
#include "src/system/plugins/pluginrun.h"
#include "src/system/plugins/pluginstore.h"
#include "src/system/plugins/signedtext.h"

#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static char served[512], card[512], card2[512], base[512];
static const char *at_root;

// --- what they call ---

static struct {
	char key[16], value[CONFIG_VALUE_SIZE];
} kept[64];
const char *config_get_copy(const char *section, const char *key, const char *fallback, char *out, size_t size) {
	assert(!strcmp(section, "plugins"));
	for (int i = 0; i < 64; i++)
		if (!strcmp(kept[i].key, key)) {
			snprintf(out, size, "%s", kept[i].value);
			return out;
		}
	snprintf(out, size, "%s", fallback);
	return out;
}
void config_set(const char *section, const char *key, const char *value) {
	assert(!strcmp(section, "plugins"));
	for (int i = 0; i < 64; i++)
		if (!kept[i].key[0] || !strcmp(kept[i].key, key)) {
			snprintf(kept[i].key, sizeof(kept[i].key), "%s", key);
			snprintf(kept[i].value, sizeof(kept[i].value), "%s", value);
			return;
		}
	assert(false);
}
bool config_get_bool(const char *section, const char *key, bool fallback) {
	char value[CONFIG_VALUE_SIZE];
	return !strcmp(config_get_copy(section, key, fallback ? "1" : "0", value, sizeof(value)), "1");
}
void config_set_bool(const char *section, const char *key, bool value) { config_set(section, key, value ? "1" : "0"); }
bool config_save(void) { return true; }

static const char *language = "Russian";
const char *lang_current(void) { return language; }
const char *sysinfo_os_version(void) { return "1.5.7"; }
const char *sysinfo_ota_repo(void) { return "somebody/something"; }
const char *storage_sd_root(void) { return at_root ? at_root : ""; }
bool storage_card_attached(void) { return at_root != NULL; }
int library_track_count(void) { return 0; }
bool storage_sd_writable(void) { return at_root != NULL; }
void wifi_get_status(wifi_status_t *out) { *out = (wifi_status_t){.state = WIFI_STATE_CONNECTED}; }
void logging_child_stdio(void) {}
void thread_be_background(const char *name) { (void)name; }

static const char *const PAGE = "https://github.com/somebody/something/releases/download/plugins/";
static int answers, asked_wrong;
static char *slurp(const char *name, size_t *length) {
	char path[1100];
	snprintf(path, sizeof(path), "%s/%s", served, name);
	FILE *file = fopen(path, "rb");
	if (!file)
		return NULL;
	char *data = malloc(1 << 20);
	*length = fread(data, 1, (1 << 20) - 1, file);
	data[*length] = '\0';
	fclose(file);
	return data;
}
bool http_get_ex(const char *url, const char *extra, bool want_error_body, char **out, size_t *out_len, size_t limit, int secs, int *status) {
	(void)extra, (void)want_error_body, (void)limit, (void)secs;
	if (!strcmp(url, "https://answer.example/answer.json")) {
		answers++;
		*out = strdup("{\"word\": \"привет\"}");
		*out_len = strlen(*out);
		*status = 200;
		return true;
	}
	if (strncmp(url, PAGE, strlen(PAGE))) {
		asked_wrong++;
		return false;
	}
	*out = slurp(url + strlen(PAGE), out_len);
	*status = *out ? 200 : 404;
	return *out != NULL;
}
const char *http_last_error(void) { return NULL; }
static FILE *stream;
bool http_stream_open(http_stream_t *st, const char *url, int secs) {
	(void)secs;
	assert(!strncmp(url, PAGE, strlen(PAGE)));
	char path[1100];
	snprintf(path, sizeof(path), "%s/%s", served, url + strlen(PAGE));
	stream = fopen(path, "rb");
	st->content_length = 0; // not told: the size of the catalog has to do
	return stream != NULL;
}
bool http_stream_resume(http_stream_t *st, const char *url, long have, int secs) {
	(void)st, (void)url, (void)have, (void)secs;
	return false;
}
int http_stream_read(http_stream_t *st, void *buf, int len) {
	(void)st;
	return (int)fread(buf, 1, (size_t)len, stream);
}
void http_stream_close(http_stream_t *st) {
	(void)st;
	if (stream)
		fclose(stream);
	stream = NULL;
}
void http_stream_wake(http_stream_t *st) { (void)st; }

// --- helpers ---

static long ms(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static pluginstore_result_t settle(void) {
	while (pluginstore_state() != PLUGINSTORE_FINISHED)
		usleep(1000);
	pluginstore_acknowledge();
	return pluginstore_result();
}
static void serve(const char *folder) { snprintf(served, sizeof(served), "%.400s/%s", base, folder); }
static pluginstore_result_t load(const char *folder) {
	serve(folder);
	assert(pluginstore_load());
	return settle();
}
static pluginstore_result_t install(const char *id) {
	assert(pluginstore_install(id));
	return settle();
}
static bool there(const char *root, const char *name) {
	char path[1100];
	snprintf(path, sizeof(path), "%s/.local/%s", root, name);
	return access(path, F_OK) == 0;
}
static void insert(const char *root) {
	at_root = root;
	plugins_set_root(root);
	usleep(200000);
}
static char *page(const char *open, const char *input, pluginrun_result_t *how) {
	char *text = pluginrun_page("probe", open, input, "", 0, pluginrun_begin(), how);
	assert(!text == (*how != PLUGINRUN_OK));
	return text;
}

// --- signatures ---

static void hex(const char *text, uint8_t *out, size_t size) {
	assert(strlen(text) == size * 2);
	for (size_t i = 0; i < size; i++) {
		unsigned byte;
		assert(sscanf(text + i * 2, "%2x", &byte) == 1);
		out[i] = (uint8_t)byte;
	}
}

static void signatures(const char *list) {
	// "<key> <signature> <message>" in hex, made by openssl
	FILE *file = fopen(list, "r");
	static char key_text[80], signature_text[200], message_text[5000];
	uint8_t key[32], signature[64], message[2500];
	int n = 0;
	while (file && fscanf(file, "%79s %199s %4999s", key_text, signature_text, message_text) == 3) {
		size_t length = strcmp(message_text, "-") ? strlen(message_text) / 2 : 0;
		hex(key_text, key, 32);
		hex(signature_text, signature, 64);
		if (length)
			hex(message_text, message, length);
		assert(crypto_ed25519_verify(key, signature, message, length));
		for (int bit = 0; bit < 512; bit += 37) {
			signature[bit / 8] ^= (uint8_t)(1 << bit % 8);
			assert(!crypto_ed25519_verify(key, signature, message, length));
			signature[bit / 8] ^= (uint8_t)(1 << bit % 8);
		}
		if (length) {
			message[length / 2] ^= 1;
			assert(!crypto_ed25519_verify(key, signature, message, length));
			message[length / 2] ^= 1;
			assert(!crypto_ed25519_verify(key, signature, message, length - 1));
		}
		key[5] ^= 4;
		assert(!crypto_ed25519_verify(key, signature, message, length));
		key[5] ^= 4;
		// The same signature with the group's order added to its second half is not one.
		static const uint8_t ORDER[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14, [31] = 0x10};
		unsigned carry = 0;
		for (int i = 0; i < 32; i++) {
			carry += signature[32 + i] + ORDER[i];
			signature[32 + i] = (uint8_t)carry;
			carry >>= 8;
		}
		assert(!crypto_ed25519_verify(key, signature, message, length));
		n++;
	}
	assert(n >= 12);
	fclose(file);
	size_t length;
	serve("ok");
	char *data = slurp("catalog.signed", &length);
	const char *text = signedtext_open("catalog", data, length);
	assert(text && text[0] == '{');
	assert(!signedtext_open("plugin", data, length)); // one is not taken for the other
	char *other = malloc(length + 1);
	for (size_t i = 0; i < length; i += i < 200 ? 1 : 97) {
		memcpy(other, data, length + 1);
		other[i] ^= 1;
		assert(!signedtext_open("catalog", other, length) || (other[i] ^ 1) == '='); // the padding says nothing
	}
	for (size_t i = 0; i < length; i += i < 200 ? 1 : 97)
		assert(!signedtext_open("catalog", data, i));
	free(other);
	free(data);
}

// --- manifests ---

static bool parse(const char *text, plugin_manifest_t *out) {
	json_doc_t doc;
	assert(json_parse(text, &doc));
	bool ok = plugin_manifest_parse(&doc, json_root(&doc), out);
	json_free(&doc);
	return ok;
}

#define SHA "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
#define FILES "\"files\": [{\"name\": \"run.sh\", \"sha256\": \"" SHA "\"}]"
#define REST "\"version\": \"1.0\", \"kind\": \"pages\", \"entry\": \"run.sh\", " FILES

static void manifests(void) {
	static plugin_manifest_t m;
	assert(parse("{\"format\": 1, \"id\": \"a-1\", \"name\": {\"en\": \"Weather\", \"ru\": \"Погода\"}, \"about\": {\"en\": \"Line\"}, " REST "}", &m));
	assert(!strcmp(m.name, "Погода") && !strcmp(m.about, "Line") && !m.text[0] && m.files == 1 && !m.has_icon && m.kind == PLUGIN_PAGES);
	language = "Deutsch";
	assert(parse("{\"format\": 1, \"id\": \"a-1\", \"name\": {\"en\": \"Weather\", \"ru\": \"Погода\"}, " REST "}", &m) && !strcmp(m.name, "Weather"));
	language = "Russian";
	// 63 bytes hold 31 letters and a half
	assert(parse("{\"format\": 1, \"id\": \"a\", \"name\": \"яяяяяяяяяяяяяяяяяяяяяяяяяяяяяяяяяяяяяяяя\", " REST "}", &m) && strlen(m.name) == 62);
	static const char *const bad[] = {
		"{\"format\": 2, \"id\": \"a\", \"name\": \"A\", " REST "}",
		"{\"id\": \"a\", \"name\": \"A\", " REST "}",
		"{\"format\": 1, \"id\": \"../a\", \"name\": \"A\", " REST "}",
		"{\"format\": 1, \"id\": \"A\", \"name\": \"A\", " REST "}",
		"{\"format\": 1, \"id\": \".new\", \"name\": \"A\", " REST "}",
		"{\"format\": 1, \"id\": \"\", \"name\": \"A\", " REST "}",
		"{\"format\": 1, \"id\": \"aaaaaaaaaaaaaaaaaaaaaaaa\", \"name\": \"A\", \"version\": \"1.0\", \"kind\": \"pages\", \"entry\": \"run.sh\"}",
		"{\"format\": 1, \"id\": \"a\", " REST "}",
		"{\"format\": 1, \"id\": \"a\", \"name\": \"A\", \"version\": \"1.0\", \"kind\": \"driver\", \"entry\": \"run.sh\", " FILES "}",
		"{\"format\": 1, \"id\": \"a\", \"name\": \"A\", \"version\": \"/..\", \"kind\": \"pages\", \"entry\": \"run.sh\", " FILES "}",
		"{\"format\": 1, \"id\": \"a\", \"name\": \"A\", \"version\": \"1.0\", \"kind\": \"pages\", \"entry\": \"other\", " FILES "}",
		"{\"format\": 1, \"id\": \"a\", \"name\": \"A\", \"version\": \"1.0\", \"kind\": \"pages\", \"entry\": \"run.sh\"}",
		"{\"format\": 1, \"id\": \"a\", \"name\": \"A\", \"version\": \"1.0\", \"kind\": \"pages\", \"entry\": \"run.sh\", \"files\": []}",
		"{\"format\": 1, \"id\": \"a\", \"name\": \"A\", \"version\": \"1.0\", \"kind\": \"pages\", \"entry\": \"../run.sh\", \"files\": [{\"name\": \"../run.sh\", \"sha256\": \"" SHA "\"}]}",
		"{\"format\": 1, \"id\": \"a\", \"name\": \"A\", \"version\": \"1.0\", \"kind\": \"pages\", \"entry\": \"run.sh\", \"files\": [{\"name\": \"run.sh\", \"sha256\": \"abc\"}]}",
		"[]",
	};
	for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
		assert(!parse(bad[i], &m) || !printf("manifest %zu was taken\n", i));
	assert(!plugin_file_name_ok(".hidden") && !plugin_file_name_ok("a/b") && !plugin_file_name_ok("a b") && !plugin_file_name_ok("") && plugin_file_name_ok("libz.so.1"));

	assert(plugin_version_compare("1.5.7", "1.5.10") < 0 && plugin_version_compare("2", "1.9.9") > 0 && !plugin_version_compare("1.0", "1") && !plugin_version_compare("1.5.7", "1.5.7") && plugin_version_compare("1.5.7-beta", "1.5.6") > 0);
}

// --- the store ---

static void store(void) {
	plugin_t plugin;
	insert(card);
	assert(!plugins_count() && load("ok") == PLUGINSTORE_OK && pluginstore_count() == 3 && there(card, "plugins/catalog.signed"));
	assert(pluginstore_find("probe") && pluginstore_fits(pluginstore_find("probe")) && !pluginstore_fits(pluginstore_find("future")));
	assert(!pluginstore_install("nobody"));
	assert(install("probe") == PLUGINSTORE_OK && plugins_count() == 1 && plugins_at(0, &plugin) && plugin.here && !strcmp(plugin.version, "1.0.0") && !strcmp(plugin.name, "Обзор карты"));
	assert(there(card, "plugins/probe/run.sh") && !there(card, "plugins/.new") && !there(card, "plugins/.old"));

	// What the catalog and the package can be made to say without the project's key.
	assert(load("forged") == PLUGINSTORE_NOT_OURS && pluginstore_count() == 3);
	assert(load("swapped") == PLUGINSTORE_OK); // signed; its package for spotify holds another plugin
	assert(install("spotify") == PLUGINSTORE_NOT_OURS && !there(card, "plugins/spotify") && !there(card, "plugins/.new"));
	assert(load("cut") == PLUGINSTORE_OK && install("spotify") == PLUGINSTORE_NOT_LOADED); // ends early
	assert(load("tampered") == PLUGINSTORE_OK);
	assert(install("probe") == PLUGINSTORE_NOT_OURS); // a file in it is not the one plugin.signed speaks of
	assert(there(card, "plugins/probe/run.sh") && plugins_at(0, &plugin) && plugin.here); // the one that was there stays
	assert(load("extra") == PLUGINSTORE_OK && install("probe") == PLUGINSTORE_OK);
	assert(!there(card, "plugins/probe/more.sh") && !there(card, "plugins/more.sh") && !there(card, "more.sh")); // nor is anything it does not speak of
	assert(load("nowhere") == PLUGINSTORE_NOT_LOADED && pluginstore_count() == 3);
	assert(load("empty") == PLUGINSTORE_OK && pluginstore_count() == 0);

	assert(load("newer") == PLUGINSTORE_OK && pluginstore_updates() == 1 && install("probe") == PLUGINSTORE_OK && pluginstore_updates() == 0);
	assert(there(card, "plugins/probe/notes-1.1.0.txt") && !there(card, "plugins/probe/notes-1.0.0.txt"));
	assert(install("spotify") == PLUGINSTORE_OK && plugins_slot("spotify") == 1 && plugins_at(1, &plugin) && plugin.kind == PLUGIN_SERVICE);

	// Another card: the places are kept, and what is on it comes after them.
	insert(NULL);
	assert(plugins_count() == 2 && plugins_at(0, &plugin) && !plugin.here && plugins_known("spotify") && !strcmp(plugin.name, "Обзор карты"));
	assert(install("spotify") == PLUGINSTORE_NO_CARD);
	insert(card2);
	assert(plugins_count() == 2 && install("spotify") == PLUGINSTORE_OK && plugins_at(1, &plugin) && plugin.here && plugins_at(0, &plugin) && !plugin.here);
	insert(NULL);
	insert(card);
	assert(plugins_at(0, &plugin) && plugin.here && !strcmp(plugin.version, "1.1.0"));
}

static void full(void) { // one more of them on a card than there is room for
	char command[1600];
	plugin_t plugin;
	insert(NULL);
	snprintf(command, sizeof(command), "rm -rf '%s/.local' && mkdir -p '%s/.local' && cp -r '%s/many' '%s/.local/plugins'", card2, card2, base, card2);
	assert(!system(command));
	insert(card2);
	int here = 0;
	for (int i = 0; i < PLUGIN_SLOTS; i++)
		here += plugins_at(i, &plugin) && plugin.here;
	assert(plugins_count() == PLUGIN_SLOTS && here == PLUGIN_SLOTS); // the places of the other card's are given away
	insert(NULL);
	insert(card);
	assert(plugins_count() == PLUGIN_SLOTS && plugins_known("probe") && plugins_known("spotify"));
}

// --- running ---

static void *stopper(void *unused) {
	(void)unused;
	usleep(300000);
	pluginrun_stop();
	return NULL;
}

static void running(void) {
	pluginrun_result_t how;
	char *text = page("env", "", &how);
	assert(text);
	char want[1200];
	snprintf(want, sizeof(want), "SONIX_CARD=%s;", card);
	assert(strstr(text, want) && strstr(text, "SONIX_LANG=ru;") && strstr(text, "SONIX_VERSION=1.5.7;") && strstr(text, "/.local/plugin-data/probe;") && !strstr(text, "SECRET"));
	free(text);
	text = page("", "", &how);
	assert(text && strstr(text, "Открыт раз: 1") && there(card, "plugin-data/probe/seen"));
	free(text);
	text = page("said", "a \"b\" $(touch x) `id` \\", &how); // an argument, not a command
	assert(text && strstr(text, "$(touch x) `id`"));
	free(text);

	text = page("net", "", &how);
	assert(text && answers == 1 && strstr(text, "200: привет"));
	free(text);
	assert(!page("again", "", &how) && how == PLUGINRUN_FAILED && answers == 7); // six a page
	assert(!page("file", "", &how) && how == PLUGINRUN_FAILED && !asked_wrong);
	assert(!page("silent", "", &how) && how == PLUGINRUN_NO_ANSWER && asked_wrong == 1);
	assert(!page("fall", "", &how) && how == PLUGINRUN_FAILED);
	assert(!page("nothing", "", &how) && how == PLUGINRUN_FAILED);
	assert(!page("flood", "", &how) && how == PLUGINRUN_FAILED);

	pthread_t thread;
	long from = ms();
	pthread_create(&thread, NULL, stopper, NULL);
	assert(!page("slow", "", &how) && how == PLUGINRUN_CANCELLED && ms() - from < 1500);
	pthread_join(thread, NULL);
	usleep(100000);
	assert(system("pgrep -f '[s]leep 31.25' > /dev/null")); // what it had started went with it

	// Changed on the card, it does not run; as it was, it does.
	char path[1100], command[2400];
	snprintf(path, sizeof(path), "%s/.local/plugins/probe/run.sh", card);
	snprintf(command, sizeof(command), "cp -p '%s' '%s.kept' && echo '#' >> '%s'", path, path, path);
	assert(!system(command));
	assert(!page("", "", &how) && how == PLUGINRUN_DAMAGED);
	snprintf(command, sizeof(command), "mv '%s.kept' '%s'", path, path);
	assert(!system(command));
	text = page("", "", &how);
	plugin_t plugin;
	assert(text && plugins_at(plugins_slot("probe"), &plugin) && !plugin.damaged);
	free(text);

	insert(NULL);
	assert(!page("", "", &how) && how == PLUGINRUN_NOT_HERE);
	insert(card);
	assert(pluginstore_remove("probe") && settle() == PLUGINSTORE_OK && !there(card, "plugins/probe") && !there(card, "plugin-data/probe") && !plugins_known("probe"));
	insert(NULL);
}

int main(int argc, char **argv) {
	assert(argc == 3);
	setvbuf(stdout, NULL, _IOLBF, 0);
	setenv("SECRET", "not for them", 1);
	snprintf(base, sizeof(base), "%s", argv[1]);
	snprintf(card, sizeof(card), "%.400s/card", base);
	snprintf(card2, sizeof(card2), "%.400s/card2", base);
	assert(!mkdir(card, 0755) && !mkdir(card2, 0755));
	signatures(argv[2]);
	manifests();
	plugins_on_stop("", pluginrun_stop);
	plugins_init();
	store();
	full();
	running();
	puts("plugins_test: signatures, manifests, the store, seventeen on a card, running ok");
	return 0;
}
