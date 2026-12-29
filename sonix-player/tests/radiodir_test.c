// The station directory's servers asked at once, and the answers kept on the card
// (radiodir.c), with a http_get() that is slow, silent or wrong on purpose.
// cc -DHOST_BUILD -Isrc -I. -Wall -Wextra -Werror -pthread
// tests/radiodir_test.c src/system/streaming/radiodir.c -o /tmp/radiodir_test
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>

#include "src/system/core/config.h"
#include "src/system/core/utils.h"
#include "src/system/net/http.h"
#include "src/system/streaming/radiodir.h"

static __thread http_outcome_t outcome;
static __thread int *answering;
static int asked[8]; // by the server's letter, atomic
static int live;	 // requests running, atomic
static char last_host[128];

void thread_be_low_priority(const char *name) { (void)name; }
void http_set_thread_answering(int *flag) { answering = flag; }
void http_last_outcome(http_outcome_t *out) { *out = outcome; }
const char *config_get_copy(const char *section, const char *key, const char *fallback, char *out, size_t size) {
	assert(!strcmp(section, "radio"));
	snprintf(out, size, "%s", !strcmp(key, "last_host") && last_host[0] ? last_host : fallback);
	return out;
}
void config_set(const char *section, const char *key, const char *value) {
	assert(!strcmp(section, "radio") && !strcmp(key, "last_host"));
	snprintf(last_host, sizeof(last_host), "%s", value);
}

// "<letter>-<kind>-<ms>": what the server does, and after how long.
bool http_get(const char *url, char **out, size_t *out_len, size_t limit, int timeout_secs) {
	char letter;
	char kind[16];
	int ms;
	(void)out_len;
	(void)limit;
	assert(timeout_secs == 12);
	assert(sscanf(url, "http://%c-%15[a-z]-%d/", &letter, kind, &ms) == 3);
	__atomic_fetch_add(&asked[letter - 'a'], 1, __ATOMIC_RELAXED);
	__atomic_fetch_add(&live, 1, __ATOMIC_RELAXED);
	memset(&outcome, 0, sizeof(outcome));
	bool ok = false;
	if (!strcmp(kind, "slow") && answering) { // the headers at once, the list later
		__atomic_store_n(answering, 1, __ATOMIC_RELAXED);
	}
	usleep((useconds_t)ms * 1000);
	if (!strcmp(kind, "list") || !strcmp(kind, "slow")) {
		*out = malloc(64);
		snprintf(*out, 64, "[{\"from\":\"%c\"}]", letter);
		outcome.status = 200;
		ok = true;
	} else if (!strcmp(kind, "page")) {
		*out = strdup("<html>Sign in</html>");
		outcome.status = 200;
		ok = true;
	} else if (!strcmp(kind, "error")) {
		outcome.status = 502;
	} else {
		outcome.fail = HTTP_FAIL_CONNECT;
	}
	__atomic_fetch_sub(&live, 1, __ATOMIC_RELAXED);
	return ok;
}

static long ms_now(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static long begun;
static bool drop_after_300(void) { return ms_now() - begun > 300; }

static radiodir_result_t ask(const char *servers, char from, long at_least, long at_most, bool (*dropped)(void)) {
	memset(asked, 0, sizeof(asked));
	setenv("SONIX_RADIO_DIRECTORY", servers, 1);
	char *body = NULL;
	begun = ms_now();
	radiodir_result_t result = radiodir_get("/json/x", dropped, &body);
	long took = ms_now() - begun;
	printf("%-44s result %d in %ld ms\n", servers, (int)result, took);
	assert(took >= at_least && took <= at_most);
	assert((body != NULL) == (result == RADIODIR_OK));
	if (from) {
		char want[64];
		snprintf(want, sizeof(want), "[{\"from\":\"%c\"}]", from);
		assert(result == RADIODIR_OK && !strcmp(body, want));
	}
	free(body);
	return result;
}

static void quiet(void) { // every request left behind has ended
	while (__atomic_load_n(&live, __ATOMIC_RELAXED)) {
		usleep(20000);
	}
	usleep(50000);
}

int main(void) {
	// The first one answers: nobody else is troubled, and it is remembered.
	ask("a-list-50,b-list-10", 'a', 40, 400, NULL);
	assert(asked[0] == 1 && asked[1] == 0 && !strcmp(last_host, "a-list-50"));

	// The first is silent: the second is asked after a moment, not after a timeout.
	ask("a-dead-6000,b-list-50", 'b', RADIODIR_HEDGE_MS, RADIODIR_HEDGE_MS + 700, NULL);
	assert(!strcmp(last_host, "b-list-50"));

	// Refused outright: the next one at once.
	ask("a-dead-10,b-error-10,c-page-10,d-list-10", 'd', 30, 700, NULL);

	// The first is only slow, and beats the second.
	ask("a-list-3000,b-list-4000", 'a', 2900, 3500, NULL);
	assert(asked[1] == 1);

	// The first has begun to answer: a second download would only slow it down.
	ask("a-slow-3500,b-list-10", 'a', 3400, 4000, NULL);
	assert(asked[1] == 0);

	// Nobody there; and somebody there, but with no list.
	assert(ask("a-dead-10,b-dead-10", 0, 0, 500, NULL) == RADIODIR_SILENT);
	assert(ask("a-dead-10,b-error-10,c-page-10", 0, 0, 700, NULL) == RADIODIR_REFUSED);

	// Something else was asked for meanwhile: nothing is waited for.
	assert(ask("a-dead-4000,b-list-10", 0, 250, 700, drop_after_300) == RADIODIR_DROPPED);
	quiet();

	// The report of a listener: one server, the next only when that one is dead.
	memset(asked, 0, sizeof(asked));
	setenv("SONIX_RADIO_DIRECTORY", "a-dead-10,b-page-10,c-list-10", 1);
	radiodir_tell("/json/url/1");
	assert(asked[0] == 1 && asked[1] == 1 && asked[2] == 0);

	// The card.
	char card[] = "/tmp/radiodir.XXXXXX", command[128];
	assert(mkdtemp(card));
	bool fresh;
	radiodir_keep("/json/tags", "[1]"); // no card yet
	assert(!radiodir_kept("/json/tags", &fresh));
	radiodir_set_root(card);
	assert(!radiodir_kept("/json/tags", &fresh));
	radiodir_keep("/json/tags", "[{\"name\":\"jazz\"}]\n");
	char *kept = radiodir_kept("/json/tags", &fresh);
	assert(kept && fresh && !strcmp(kept, "[{\"name\":\"jazz\"}]"));
	free(kept);
	assert(!radiodir_kept("/json/other", &fresh));
	radiodir_keep("/json/cut", "[{\"name\":\"ja"); // cut short: not kept
	assert(!radiodir_kept("/json/cut", &fresh));

	// Two days old: still there, and known to be old. From the future: old too.
	snprintf(command, sizeof(command), "touch -d '2 days ago' %s/.local/radio/*", card);
	assert(system(command) == 0);
	kept = radiodir_kept("/json/tags", &fresh);
	assert(kept && !fresh);
	free(kept);
	snprintf(command, sizeof(command), "touch -d 'next year' %s/.local/radio/*", card);
	assert(system(command) == 0);
	kept = radiodir_kept("/json/tags", &fresh);
	assert(kept && !fresh);
	free(kept);

	// Torn by a card pulled out: as if it were not there.
	snprintf(command, sizeof(command), "for f in %s/.local/radio/*; do truncate -s -2 $f; done", card);
	assert(system(command) == 0);
	assert(!radiodir_kept("/json/tags", &fresh));

	// Not without end.
	for (int i = 0; i < 80; i++) {
		char path[32];
		snprintf(path, sizeof(path), "/json/%d", i);
		radiodir_keep(path, "[]");
	}
	snprintf(command, sizeof(command), "test $(ls %s/.local/radio | wc -l) -eq 60", card);
	assert(system(command) == 0);
	radiodir_set_root(NULL);
	assert(!radiodir_kept("/json/79", &fresh));
	snprintf(command, sizeof(command), "rm -r %s", card);
	assert(system(command) == 0);
	puts("radiodir_test: ok");
	return 0;
}
