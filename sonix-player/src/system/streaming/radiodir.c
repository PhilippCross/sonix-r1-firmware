#include "radiodir.h"

#include <dirent.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "src/system/core/config.h"
#include "src/system/core/utils.h"
#include "src/system/net/http.h"

// "all" is every machine of the directory under one name; the others are the
// machines themselves, for the day that name points at a dead one.
static const char *const HOSTS[] = {
	"all.api.radio-browser.info",
	"de1.api.radio-browser.info",
	"fi1.api.radio-browser.info",
	"at1.api.radio-browser.info",
	"de2.api.radio-browser.info",
};
#define HOST_COUNT ((int)(sizeof(HOSTS) / sizeof(HOSTS[0])))
#define HOST_MAX 128
#define ORDER_MAX (HOST_COUNT + 2)

#define TIMEOUT_SECS 12
#define BODY_MAX (1024 * 1024)
#define PATH_LEN 1400
// Requests nobody waits for any more run on to their timeout. No more than this
// many at once, those included.
#define RUNNERS_MAX 8

// ---------------------------------------------------------------------------
// the servers
// ---------------------------------------------------------------------------

// One question put to several servers. Whoever is done with it last frees it: a
// server may answer long after the asker has gone.
typedef struct {
	pthread_mutex_t lock;
	pthread_cond_t wake;
	int refs;
	int running;
	int refused;
	int answering; // set by http.c when a server's status comes
	char *body;
	char winner[HOST_MAX];
	char path[PATH_LEN];
} race_t;

typedef struct {
	race_t *race;
	char host[HOST_MAX];
} runner_t;

static int runners; // atomic

static long now_ms(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void race_release(race_t *race) {
	pthread_mutex_lock(&race->lock);
	bool last = --race->refs == 0;
	pthread_mutex_unlock(&race->lock);
	if (last) {
		pthread_cond_destroy(&race->wake);
		pthread_mutex_destroy(&race->lock);
		free(race->body);
		free(race);
	}
}

// A page put in the way -- a hotel's sign-in, a proxy's apology -- answers too.
static bool is_list(const char *body) {
	size_t skip = body ? strspn(body, " \t\r\n") : 0;
	return body && body[skip] == '[';
}

static void *runner_main(void *arg) {
	runner_t *me = arg;
	race_t *race = me->race;
	thread_be_low_priority("radio directory request");

	char url[HOST_MAX + PATH_LEN + 8];
	snprintf(url, sizeof(url), "http://%s%s", me->host, race->path);
	char *body = NULL;
	http_set_thread_answering(&race->answering);
	bool ok = http_get(url, &body, NULL, BODY_MAX, TIMEOUT_SECS) && is_list(body);
	http_set_thread_answering(NULL);
	http_outcome_t outcome;
	http_last_outcome(&outcome);

	pthread_mutex_lock(&race->lock);
	race->running--;
	if (ok && !race->body) {
		race->body = body;
		body = NULL;
		snprintf(race->winner, sizeof(race->winner), "%s", me->host);
	} else if (!ok) {
		__atomic_store_n(&race->answering, 0, __ATOMIC_RELAXED);
		race->refused += outcome.fail == HTTP_FAIL_NONE;
	}
	pthread_cond_signal(&race->wake);
	pthread_mutex_unlock(&race->lock);
	if (!ok) {
		fprintf(stderr, "radio: %s did not answer with a list (status %d, failure %d)\n", me->host, outcome.status, (int)outcome.fail);
	}

	free(body);
	race_release(race);
	free(me);
	__atomic_fetch_sub(&runners, 1, __ATOMIC_RELAXED);
	return NULL;
}

// With race->lock held.
static bool runner_start(race_t *race, const char *host) {
	runner_t *me = calloc(1, sizeof(*me));
	if (!me) {
		return false;
	}
	me->race = race;
	snprintf(me->host, sizeof(me->host), "%s", host);

	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_attr_setstacksize(&attr, 256 * 1024);
	race->refs++;
	race->running++;
	__atomic_fetch_add(&runners, 1, __ATOMIC_RELAXED);
	pthread_t thread;
	bool ok = pthread_create(&thread, &attr, runner_main, me) == 0;
	pthread_attr_destroy(&attr);
	if (!ok) {
		race->refs--;
		race->running--;
		__atomic_fetch_sub(&runners, 1, __ATOMIC_RELAXED);
		free(me);
	}
	return ok;
}

static void order_add(char order[][HOST_MAX], int *count, const char *host) {
	if (!host || !host[0] || *count >= ORDER_MAX) {
		return;
	}
	for (int i = 0; i < *count; i++) {
		if (strcmp(order[i], host) == 0) {
			return;
		}
	}
	snprintf(order[(*count)++], HOST_MAX, "%.*s", HOST_MAX - 1, host);
}

// [radio] api_host in the config is asked first when it is set. The directory has
// changed which machines it answers on before, and a player that can be pointed at
// the new one by editing a line beats a player that needs a new build. Then the
// one that answered last.
static int host_order(char order[][HOST_MAX]) {
	int count = 0;
	char value[CONFIG_VALUE_SIZE];
#ifdef HOST_BUILD
	// The tests' own servers, instead of the real ones: "host:port,host:port".
	const char *mocks = getenv("SONIX_RADIO_DIRECTORY");
	if (mocks) {
		snprintf(value, sizeof(value), "%s", mocks);
		char *rest = NULL;
		for (char *host = strtok_r(value, ",", &rest); host; host = strtok_r(NULL, ",", &rest)) {
			order_add(order, &count, host);
		}
		return count;
	}
#endif
	order_add(order, &count, config_get_copy("radio", "api_host", "", value, sizeof(value)));
	order_add(order, &count, config_get_copy("radio", "last_host", "", value, sizeof(value)));
	for (int i = 0; i < HOST_COUNT; i++) {
		order_add(order, &count, HOSTS[i]);
	}
	return count;
}

static void remember_host(const char *host) {
	char value[CONFIG_VALUE_SIZE];
	const char *last = config_get_copy("radio", "last_host", "", value, sizeof(value));
	if (!last || strcmp(last, host) != 0) {
		config_set("radio", "last_host", host);
	}
}

radiodir_result_t radiodir_get(const char *path, bool (*dropped)(void), char **out) {
	race_t *race = calloc(1, sizeof(*race));
	if (!race) {
		return RADIODIR_SILENT;
	}
	pthread_condattr_t attr;
	pthread_condattr_init(&attr);
	pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
	pthread_cond_init(&race->wake, &attr);
	pthread_condattr_destroy(&attr);
	pthread_mutex_init(&race->lock, NULL);
	race->refs = 1;
	snprintf(race->path, sizeof(race->path), "%s", path);

	char order[ORDER_MAX][HOST_MAX];
	int count = host_order(order);
	int asked = 0;
	const long begun = now_ms();
	long asked_at = begun;
	radiodir_result_t result = RADIODIR_SILENT;
	char *body = NULL;
	char winner[HOST_MAX] = "";

	pthread_mutex_lock(&race->lock);
	for (;;) {
		if (race->body) {
			body = race->body;
			race->body = NULL;
			snprintf(winner, sizeof(winner), "%s", race->winner);
			result = RADIODIR_OK;
			break;
		}
		if (dropped && dropped()) {
			result = RADIODIR_DROPPED;
			break;
		}
		long now = now_ms();
		if ((asked == count && race->running == 0) || now - begun >= RADIODIR_DEADLINE_MS) {
			result = race->refused ? RADIODIR_REFUSED : RADIODIR_SILENT;
			break;
		}
		long patience = __atomic_load_n(&race->answering, __ATOMIC_RELAXED) ? RADIODIR_ANSWERING_MS : RADIODIR_HEDGE_MS;
		if (asked < count && (race->running == 0 || now - asked_at >= patience) && __atomic_load_n(&runners, __ATOMIC_RELAXED) < RUNNERS_MAX) {
			runner_start(race, order[asked++]);
			asked_at = now;
			continue;
		}
		struct timespec until;
		clock_gettime(CLOCK_MONOTONIC, &until);
		until.tv_nsec += 100 * 1000000L;
		if (until.tv_nsec >= 1000000000L) {
			until.tv_nsec -= 1000000000L;
			until.tv_sec++;
		}
		pthread_cond_timedwait(&race->wake, &race->lock, &until);
	}
	pthread_mutex_unlock(&race->lock);
	race_release(race);

	if (result == RADIODIR_OK) {
		fprintf(stderr, "radio: the directory answered in %ld ms (%s, %d asked)\n", now_ms() - begun, winner, asked);
		remember_host(winner);
		*out = body;
	}
	return result;
}

void radiodir_tell(const char *path) {
	char order[ORDER_MAX][HOST_MAX];
	int count = host_order(order);
	for (int i = 0; i < count && i < 2; i++) {
		char url[HOST_MAX + PATH_LEN + 8];
		snprintf(url, sizeof(url), "http://%s%s", order[i], path);
		char *body = NULL;
		if (http_get(url, &body, NULL, BODY_MAX, TIMEOUT_SECS)) {
			free(body);
			return;
		}
	}
}

// ---------------------------------------------------------------------------
// what is kept on the card
//
// One file an answer: the path it answers on the first line, the answer after it.
// ---------------------------------------------------------------------------

#define KEEP_FOLDER ".local/radio"
#define KEEP_MAX 60 // about 100 KB each
#define KEEP_FRESH_SECS (24 * 3600)

static pthread_mutex_t card_lock = PTHREAD_MUTEX_INITIALIZER;
static char card_root[256];

void radiodir_set_root(const char *sd_root) {
	pthread_mutex_lock(&card_lock);
	snprintf(card_root, sizeof(card_root), "%s", sd_root ? sd_root : "");
	pthread_mutex_unlock(&card_lock);
}

static void kept_file(const char *path, char *out, size_t size) {
	uint64_t hash = 14695981039346656037ull;
	for (const char *p = path; *p; p++) {
		hash = (hash ^ (unsigned char)*p) * 1099511628211ull;
	}
	snprintf(out, size, "%s/" KEEP_FOLDER "/%016llx.json", card_root, (unsigned long long)hash);
}

char *radiodir_kept(const char *path, bool *fresh) {
	char file[400];
	char *data = NULL;
	struct stat st;
	*fresh = false;

	pthread_mutex_lock(&card_lock);
	FILE *f = NULL;
	if (card_root[0]) {
		kept_file(path, file, sizeof(file));
		f = fopen(file, "rb");
	}
	if (f && fstat(fileno(f), &st) == 0 && st.st_size > 0 && st.st_size <= BODY_MAX + PATH_LEN) {
		data = malloc((size_t)st.st_size + 1);
		size_t got = data ? fread(data, 1, (size_t)st.st_size, f) : 0;
		if (data) {
			data[got] = '\0';
		}
		if (got != (size_t)st.st_size) {
			free(data);
			data = NULL;
		}
	}
	if (f) {
		fclose(f);
	}
	pthread_mutex_unlock(&card_lock);
	if (!data) {
		return NULL;
	}

	// Another list's, or cut short by a card pulled out.
	size_t head = strlen(path), len = strlen(data);
	if (len < head + 3 || strncmp(data, path, head) != 0 || data[head] != '\n' || !is_list(data + head + 1) || data[len - 1] != ']') {
		free(data);
		return NULL;
	}
	memmove(data, data + head + 1, len - head);
	time_t now = time(NULL);
	*fresh = now >= st.st_mtime && now - st.st_mtime < KEEP_FRESH_SECS;
	return data;
}

// Room for one more: the list that was asked for longest ago goes.
static void make_room(const char *folder) {
	DIR *dir = opendir(folder);
	if (!dir) {
		return;
	}
	char oldest[600] = "";
	time_t oldest_at = 0;
	int count = 0;
	struct dirent *de;
	while ((de = readdir(dir)) != NULL) {
		if (de->d_name[0] == '.') {
			continue;
		}
		char file[600];
		struct stat st;
		snprintf(file, sizeof(file), "%s/%s", folder, de->d_name);
		if (stat(file, &st) != 0) {
			continue;
		}
		count++;
		if (!oldest[0] || st.st_mtime < oldest_at) {
			oldest_at = st.st_mtime;
			snprintf(oldest, sizeof(oldest), "%s", file);
		}
	}
	closedir(dir);
	if (count >= KEEP_MAX && oldest[0]) {
		unlink(oldest);
	}
}

void radiodir_keep(const char *path, const char *body) {
	size_t len = strlen(body);
	while (len && strchr(" \t\r\n", body[len - 1])) {
		len--;
	}
	if (!len || body[len - 1] != ']') {
		return; // cut at BODY_MAX
	}

	pthread_mutex_lock(&card_lock);
	if (card_root[0]) {
		char folder[300], file[400], part[410];
		snprintf(folder, sizeof(folder), "%s/.local", card_root);
		mkdir(folder, 0777);
		snprintf(folder, sizeof(folder), "%s/" KEEP_FOLDER, card_root);
		mkdir(folder, 0777);
		kept_file(path, file, sizeof(file));
		if (access(file, F_OK) != 0) {
			make_room(folder);
		}
		snprintf(part, sizeof(part), "%s.part", file);
		FILE *f = fopen(part, "wb");
		if (f) {
			bool ok = fprintf(f, "%s\n", path) > 0 && fwrite(body, 1, len, f) == len;
			ok = fclose(f) == 0 && ok;
			if (!ok || rename(part, file) != 0) {
				unlink(part);
			}
		}
	}
	pthread_mutex_unlock(&card_lock);
}
