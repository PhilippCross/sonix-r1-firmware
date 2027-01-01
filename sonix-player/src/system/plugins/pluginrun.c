#define _GNU_SOURCE
#include "pluginrun.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "plugins.h"
#include "src/system/core/json.h"
#include "src/system/core/logging.h"
#include "src/system/device/sysinfo.h"
#include "src/system/library/library.h"
#include "src/system/net/http.h"

#define PAGE_MAX_BYTES (256 * 1024)
#define OPEN_MAX_BYTES 640
#define STATUS_AT 6 // in the environment: the one that changes from run to run
#define NOW_AT 10	// and the one that only pages have
#define FETCH_MAX_BYTES (512 * 1024)
#define FETCH_TIMEOUT_SECS 15
#define FETCHES 6 // a page may need more than one address
#define PROGRAM_MEMORY (24 * 1024 * 1024)

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t running_lock = PTHREAD_MUTEX_INITIALIZER; // one program at a time
static unsigned wanted;

unsigned pluginrun_begin(void) {
	pthread_mutex_lock(&lock);
	if (++wanted == 0)
		wanted++;
	unsigned ticket = wanted;
	pthread_mutex_unlock(&lock);
	return ticket;
}

static bool current(unsigned ticket) {
	pthread_mutex_lock(&lock);
	bool same = ticket == wanted;
	pthread_mutex_unlock(&lock);
	return same;
}

void pluginrun_stop(void) {
	pluginrun_begin();
	// Whoever runs one looks every tenth of a second, and lets go of this after it.
	pthread_mutex_lock(&running_lock);
	pthread_mutex_unlock(&running_lock);
}

static long now_ms(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (long)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

static void close_fd(int *fd) {
	if (*fd >= 0)
		close(*fd);
	*fd = -1;
}

// One run: `in` to its standard input, its standard output back.
static char *run(char *const argv[], char *const env[], const char *folder, const char *in, size_t in_length, int secs, unsigned ticket, pluginrun_result_t *how) {
	int to[2] = {-1, -1}, from[2] = {-1, -1};
	char *out = malloc(PAGE_MAX_BYTES + 1);
	*how = PLUGINRUN_FAILED;
	if (!out || pipe2(to, O_CLOEXEC) || pipe2(from, O_CLOEXEC)) {
		close_fd(&to[0]), close_fd(&to[1]), close_fd(&from[0]), close_fd(&from[1]);
		free(out);
		return NULL;
	}
	pid_t pid = fork();
	if (pid == 0) {
		// Only async-signal-safe calls between here and the program.
		logging_child_stdio();
		setpgid(0, 0); // what it starts goes with it
		signal(SIGPIPE, SIG_DFL);
		struct rlimit memory = {PROGRAM_MEMORY, PROGRAM_MEMORY}, seconds = {(rlim_t)secs, (rlim_t)secs}, core = {0, 0};
#ifndef __mips__
		if (getenv("SONIX_PLUGIN_NO_LIMIT")) // the player's own programs in qemu, which wants more for itself
			memory.rlim_cur = memory.rlim_max = RLIM_INFINITY;
#endif
		setrlimit(RLIMIT_DATA, &memory);
		setrlimit(RLIMIT_CPU, &seconds);
		setrlimit(RLIMIT_CORE, &core);
		if (setpriority(PRIO_PROCESS, 0, 10)) {
		}
		if (dup2(to[0], STDIN_FILENO) < 0 || dup2(from[1], STDOUT_FILENO) < 0 || chdir(folder))
			_exit(126);
		execve(argv[0], argv, env);
		_exit(127);
	}
	close_fd(&to[0]);
	close_fd(&from[1]);
	size_t have = 0, sent = 0;
	bool ended = false, cancelled = false;
	if (pid > 0) {
		setpgid(pid, pid);
		fcntl(to[1], F_SETFL, O_NONBLOCK);
		fcntl(from[0], F_SETFL, O_NONBLOCK);
		if (!in_length)
			close_fd(&to[1]);
		long until = now_ms() + secs * 1000L;
		while (!ended && !cancelled && now_ms() < until) {
			struct pollfd on[2] = {{.fd = from[0], .events = POLLIN}, {.fd = to[1], .events = POLLOUT}};
			int ready = poll(on, to[1] >= 0 ? 2 : 1, 100);
			cancelled = !current(ticket);
			if (ready <= 0)
				continue;
			if (to[1] >= 0 && on[1].revents) {
				ssize_t wrote = write(to[1], in + sent, in_length - sent);
				if (wrote > 0)
					sent += (size_t)wrote;
				if (sent == in_length || (wrote < 0 && errno != EAGAIN && errno != EINTR))
					close_fd(&to[1]); // it may not care to read it all
			}
			if (on[0].revents) {
				char more[4096];
				ssize_t got = read(from[0], more, sizeof(more));
				if (got > 0) {
					if (have + (size_t)got > PAGE_MAX_BYTES)
						break;
					memcpy(out + have, more, (size_t)got);
					have += (size_t)got;
				} else if (got == 0 || (errno != EAGAIN && errno != EINTR))
					ended = true;
			}
		}
		// It wrote its page and closed the pipe: a moment to leave by itself.
		int status = 0;
		pid_t gone = 0;
		for (int i = 0; ended && i < 50 && (gone = waitpid(pid, &status, WNOHANG)) == 0; i++)
			usleep(10000);
		kill(-pid, SIGKILL);
		if (gone != pid) {
			while ((gone = waitpid(pid, &status, 0)) < 0 && errno == EINTR) {
			}
		}
		if (cancelled)
			*how = PLUGINRUN_CANCELLED;
		else if (ended && have && WIFEXITED(status) && WEXITSTATUS(status) == 0)
			*how = PLUGINRUN_OK;
		else
			printf("plugins: %s %s\n", argv[0], !ended ? "took too long, or wrote too much" : !WIFEXITED(status) ? "was killed" : WEXITSTATUS(status) < 126 ? "ended with an error" : "could not be started");
	}
	close_fd(&to[1]);
	close_fd(&from[0]);
	out[have] = '\0';
	if (*how == PLUGINRUN_OK)
		return out;
	free(out);
	return NULL;
}

static bool address_ok(const char *url) {
#ifdef HOST_BUILD
	if (getenv("SONIX_PLUGIN_STORE") && !strncmp(url, "http://127.0.0.1:", 17))
		return true;
#endif
	return !strncmp(url, "https://", 8);
}

bool pluginrun_env(const char *id, const char *folder, pluginrun_env_t *out) {
	// <card>/.local/plugins/<id>
	char card[600], data[700];
	snprintf(card, sizeof(card), "%s", folder);
	for (int i = 0; i < 3; i++) {
		char *last = strrchr(card, '/');
		if (!last)
			return false;
		*last = '\0';
	}
	snprintf(data, sizeof(data), "%s/.local/plugin-data", card);
	mkdir(data, 0755);
	snprintf(data, sizeof(data), "%s/.local/plugin-data/%s", card, id);
	mkdir(data, 0755);

	int n = 0;
	size_t size = sizeof(out->text[0]);
	snprintf(out->text[n++], size, "SONIX_PLUGIN=%s", folder);
	snprintf(out->text[n++], size, "SONIX_DATA=%s", data);
	snprintf(out->text[n++], size, "HOME=%s", data);
	snprintf(out->text[n++], size, "SONIX_CARD=%s", card);
	snprintf(out->text[n++], size, "SONIX_LANG=%s", plugins_language());
	snprintf(out->text[n++], size, "SONIX_VERSION=%s", sysinfo_os_version());
	snprintf(out->text[n++], size, "SONIX_STATUS=0");
	snprintf(out->text[n++], size, "SONIX_LISTENS=%s/.local/listens", card);
	snprintf(out->text[n++], size, "SONIX_TRACKS=%d", library_track_count());
	if (getenv("TZ")) // so that its evenings are the player's
		snprintf(out->text[n++], size, "TZ=%s", getenv("TZ"));
	out->list[0] = "PATH=/usr/bin:/bin:/usr/sbin:/sbin";
	for (int i = 0; i < n; i++)
		out->list[i + 1] = out->text[i];
	out->list[n + 1] = NULL;
	return true;
}

char *pluginrun_page(const char *id, const char *open, const char *input, const char *now, int seconds, unsigned ticket, pluginrun_result_t *how) {
	char path[700], folder[600];
	*how = PLUGINRUN_NOT_HERE;
	if (!plugins_program(id, path, sizeof(path), folder, sizeof(folder))) {
		plugin_t plugin;
		if (plugins_at(plugins_slot(id), &plugin) && plugin.damaged)
			*how = PLUGINRUN_DAMAGED;
		return NULL;
	}
	char at[OPEN_MAX_BYTES], *status;
	snprintf(at, sizeof(at), "%s", open);
	pluginrun_env_t *env = malloc(sizeof(*env));
	if (!env || !pluginrun_env(id, folder, env)) {
		free(env);
		return NULL;
	}
	status = env->text[STATUS_AT];
	int last = 0;
	while (env->list[last])
		last++;
	snprintf(env->text[NOW_AT], sizeof(env->text[0]), "SONIX_NOW=%s", now);
	env->list[last] = env->text[NOW_AT];
	env->list[last + 1] = NULL;
	if (seconds < PLUGINRUN_SECS)
		seconds = PLUGINRUN_SECS;
	if (seconds > PLUGINRUN_SECS_MOST)
		seconds = PLUGINRUN_SECS_MOST;

	char *body = NULL, *page = NULL;
	size_t body_length = 0;
	for (int fetches = 0;; fetches++) {
		char *const argv[] = {path, at, (char *)input, NULL};
		*how = PLUGINRUN_CANCELLED;
		page = NULL;
		pthread_mutex_lock(&running_lock);
		if (current(ticket))
			page = run(argv, env->list, folder, body, body_length, seconds, ticket, how);
		pthread_mutex_unlock(&running_lock);
		free(body);
		body = NULL;
		body_length = 0;
		json_doc_t doc;
		char url[1024] = "";
		if (page && json_parse(page, &doc)) {
			if (json_obj_str(&doc, json_root(&doc), "fetch", url, sizeof(url)))
				json_obj_str(&doc, json_root(&doc), "open", at, sizeof(at));
			json_free(&doc);
		}
		if (!page || !url[0]) {
			free(env);
			return page;
		}
		free(page);
		page = NULL;
		if (fetches == FETCHES || !address_ok(url)) {
			printf("plugins: %s asks for %s\n", id, fetches == FETCHES ? "too many addresses" : "an address that is not https");
			*how = PLUGINRUN_FAILED;
			free(env);
			return NULL;
		}
		int said = 0;
		bool answered = http_get_ex(url, NULL, true, &body, &body_length, FETCH_MAX_BYTES, FETCH_TIMEOUT_SECS, &said);
		if (!answered) {
			body = NULL;
			body_length = 0;
		}
		snprintf(status, sizeof(env->text[0]), "SONIX_STATUS=%d", said);
		if (!answered && !said) {
			*how = current(ticket) ? PLUGINRUN_NO_ANSWER : PLUGINRUN_CANCELLED;
			free(env);
			return NULL;
		}
	}
}
