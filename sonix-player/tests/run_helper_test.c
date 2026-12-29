/*
 * cc -std=gnu11 -O1 -g -Wall -Wextra -DHOST_BUILD -I. tests/run_helper_test.c -o /tmp/run_helper_test
 * /tmp/run_helper_test
 *
 * src/system/core/run.c, the shell-free replacement for system(): arguments
 * stay whole whatever they contain, stdin and stdout go through pipes, exit
 * codes come back, and a script's values arrive as $1, $2. Runs /bin/sh,
 * cat, printf and true from PATH and a temporary file; no device access.
 */
#include "src/system/core/run.c"

#include <assert.h>
#include <stdlib.h>

// The real one (logging.c) routes the child's output into the player's log;
// the test has no log and keeps the child's stdio as it is.
void logging_child_stdio(void) {}

int main(void) {
	char out[64];

	// An argument with spaces, quotes and a semicolon is one argument: printf
	// sees it as its format, and nothing after the semicolon runs.
	const char *const tricky[] = {"printf", "%s|", "a b 'c' \"d\"; echo injected", NULL};
	assert(run_program(tricky, NULL, 0, out, sizeof(out), false) == 0);
	assert(strcmp(out, "a b 'c' \"d\"; echo injected|") == 0);

	// stdin in, stdout back.
	const char *const cat[] = {"cat", NULL};
	assert(run_program(cat, "theme:2", 7, out, sizeof(out), false) == 0);
	assert(strcmp(out, "theme:2") == 0);

	// Output longer than the buffer: cut, terminated, and the child is not
	// left blocked on a full pipe (this would hang otherwise).
	char small[5];
	const char *const big[] = {"/bin/sh", "-c", "i=0; while [ $i -lt 20000 ]; do printf 0123456789; i=$((i+1)); done", NULL};
	assert(run_program(big, NULL, 0, small, sizeof(small), false) == 0);
	assert(strcmp(small, "0123") == 0);

	// Exit codes, a missing program, a signal.
	const char *const seven[] = {"/bin/sh", "-c", "exit 7", NULL};
	assert(run_argv(seven) == 7);
	const char *const missing[] = {"no-such-program-sonix-test", NULL};
	assert(run_program(missing, NULL, 0, NULL, 0, true) == 127);
	const char *const killed[] = {"/bin/sh", "-c", "kill -9 $$", NULL};
	assert(run_argv(killed) == -1);
	assert(run_argv(NULL) == -1);

	// A script's values as $1 and $2, whole, whatever they hold.
	char path[] = "/tmp/run_helper_test_XXXXXX";
	int fd = mkstemp(path);
	assert(fd >= 0);
	close(fd);
	const char *const args[] = {"R1 'U-DISK'; touch /tmp/run_helper_test_pwned", path, NULL};
	assert(run_shell("printf '%s' \"$1\" > \"$2\"", args, false) == 0);
	assert(access("/tmp/run_helper_test_pwned", F_OK) != 0);
	char *got = NULL;
	{
		FILE *f = fopen(path, "r");
		assert(f);
		char buf[128] = {0};
		size_t n = fread(buf, 1, sizeof(buf) - 1, f);
		fclose(f);
		buf[n] = '\0';
		got = strdup(buf);
	}
	assert(strcmp(got, "R1 'U-DISK'; touch /tmp/run_helper_test_pwned") == 0);
	free(got);

	// write_text_file: the existing file rewritten whole; a missing one is not
	// created.
	assert(write_text_file(path, "1\n"));
	const char *const show[] = {"cat", path, NULL};
	assert(run_program(show, NULL, 0, out, sizeof(out), false) == 0);
	assert(strcmp(out, "1\n") == 0);
	unlink(path);
	assert(!write_text_file(path, "0\n"));
	assert(access(path, F_OK) != 0);

	puts("PASS: run_program/run_shell keep arguments whole, pipe stdin/stdout, report exit codes; write_text_file");
	return 0;
}
