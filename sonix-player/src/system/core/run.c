#define _GNU_SOURCE // pipe2
#include "run.h"

#include "src/system/core/logging.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

// Between fork and exec the child may only do async-signal-safe things (the
// parent has other threads, whose locks the child inherits held), and in a
// profiling build it must not write profile counters either: see the same
// attribute in logging.c.
#if defined(__has_attribute)
#if __has_attribute(no_profile_instrument_function)
#define RUN_CHILD __attribute__((no_profile_instrument_function, noreturn))
#endif
#endif
#ifndef RUN_CHILD
#define RUN_CHILD __attribute__((noreturn))
#endif

static void close_pair(int fds[2]) {
	for (int i = 0; i < 2; i++) {
		if (fds[i] >= 0) {
			close(fds[i]);
			fds[i] = -1;
		}
	}
}

RUN_CHILD static void child(const char *const argv[], int in_read, int out_write, bool quiet) {
	logging_child_stdio();

	int null = open("/dev/null", O_RDWR);
	dup2(in_read >= 0 ? in_read : null, STDIN_FILENO);
	if (out_write >= 0) {
		dup2(out_write, STDOUT_FILENO);
	} else if (quiet) {
		dup2(null, STDOUT_FILENO);
	}
	if (quiet) {
		dup2(null, STDERR_FILENO);
	}
	// execvp's prototype predates const; it does not write to the strings.
	execvp(argv[0], (char *const *)argv);
	_exit(127);
}

int run_program(const char *const argv[], const void *in, size_t in_len, char *out, size_t out_size, bool quiet) {
	if (!argv || !argv[0]) {
		return -1;
	}
	if (out && out_size) {
		out[0] = '\0';
	}

	int in_pipe[2] = {-1, -1};
	int out_pipe[2] = {-1, -1};
	if ((in && pipe2(in_pipe, O_CLOEXEC) != 0) || (out && pipe2(out_pipe, O_CLOEXEC) != 0)) {
		fprintf(stderr, "run: %s: pipe: %s\n", argv[0], strerror(errno));
		close_pair(in_pipe);
		close_pair(out_pipe);
		return -1;
	}

	pid_t pid = fork();
	if (pid < 0) {
		fprintf(stderr, "run: %s: fork: %s\n", argv[0], strerror(errno));
		close_pair(in_pipe);
		close_pair(out_pipe);
		return -1;
	}
	if (pid == 0) {
		child(argv, in_pipe[0], out_pipe[1], quiet);
	}

	// The parent keeps only its own ends. SIGPIPE is ignored (main.c), so a
	// child that exits without reading its input costs an EPIPE here, not the
	// player.
	if (in) {
		close(in_pipe[0]);
		const char *p = in;
		size_t left = in_len;
		while (left > 0) {
			ssize_t n = write(in_pipe[1], p, left);
			if (n < 0 && errno == EINTR) {
				continue;
			}
			if (n <= 0) {
				break;
			}
			p += n;
			left -= (size_t)n;
		}
		close(in_pipe[1]);
	}
	if (out) {
		close(out_pipe[1]);
		size_t have = 0;
		char sink[256];
		for (;;) {
			bool room = out_size > 0 && have < out_size - 1;
			char *dest = room ? out + have : sink;
			size_t want = room ? out_size - 1 - have : sizeof(sink);
			ssize_t n = read(out_pipe[0], dest, want);
			if (n < 0 && errno == EINTR) {
				continue;
			}
			if (n <= 0) {
				break;
			}
			if (room) {
				have += (size_t)n;
			}
		}
		if (out_size) {
			out[have] = '\0';
		}
		close(out_pipe[0]);
	}

	int status = 0;
	while (waitpid(pid, &status, 0) < 0) {
		if (errno != EINTR) {
			fprintf(stderr, "run: %s: waitpid: %s\n", argv[0], strerror(errno));
			return -1;
		}
	}
	return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

int run_argv(const char *const argv[]) { return run_program(argv, NULL, 0, NULL, 0, false); }

int run_shell(const char *script, const char *const args[], bool quiet) {
	// sh -c SCRIPT NAME ARG1 ARG2 ...: NAME becomes $0, the rest $1, $2...
	const char *argv[16] = {"/bin/sh", "-c", script, "sh"};
	size_t n = 4;
	for (size_t i = 0; args && args[i]; i++) {
		if (n + 1 >= sizeof(argv) / sizeof(argv[0])) {
			fprintf(stderr, "run: too many arguments for a script\n");
			return -1;
		}
		argv[n++] = args[i];
	}
	argv[n] = NULL;
	return run_program(argv, NULL, 0, NULL, 0, quiet);
}

bool write_text_file(const char *path, const char *text) {
	int fd = open(path, O_WRONLY | O_TRUNC | O_CLOEXEC);
	if (fd < 0) {
		return false;
	}
	size_t left = strlen(text);
	bool ok = true;
	while (left > 0) {
		ssize_t n = write(fd, text, left);
		if (n < 0 && errno == EINTR) {
			continue;
		}
		if (n <= 0) {
			ok = false;
			break;
		}
		text += n;
		left -= (size_t)n;
	}
	int saved = errno;
	if (close(fd) != 0 && ok) {
		ok = false;
		saved = errno;
	}
	errno = saved;
	return ok;
}
