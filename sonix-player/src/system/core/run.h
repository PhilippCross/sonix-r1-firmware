#ifndef SONIX_RUN_H
#define SONIX_RUN_H

#include <stdbool.h>
#include <stddef.h>

// Running another program without a shell.
//
// system() hands its command line to /bin/sh, so a path or a name pasted into
// it with snprintf is read as shell syntax: a space splits it in two, a quote
// or a semicolon ends it and starts something else. These take the arguments
// as a list and exec the program itself, so an argument is only ever an
// argument. They also reap the child here, as adb.c's run_script() does.
//
// The child goes through logging_child_stdio() first: inherited descriptors
// are made close-on-exec (no daemon keeps a track or a database open) and its
// output lands in the player's log, stamped like the player's own.

// Runs argv[0] with argv, a NULL-terminated list. A name without a slash is
// looked up on PATH, as the shell would.
//
//   in, in_len   when `in` is not NULL, written to the child's stdin, which is
//                then closed. Meant for a few bytes: it is all written before
//                any output is read. Otherwise stdin is /dev/null.
//   out          when not NULL, receives the first out_size - 1 bytes of the
//                child's stdout, NUL-terminated; anything after that is read
//                and dropped, so the child never blocks on a full pipe.
//   quiet        stderr, and stdout when it is not captured, go to /dev/null
//                instead of the log -- the "2>/dev/null" of a shell command.
//
// Returns the exit status, 0..255, or -1 when the program could not be
// started or was killed by a signal. 127 is "not found", as from the shell.
int run_program(const char *const argv[], const void *in, size_t in_len, char *out, size_t out_size, bool quiet);

// The plain case: no input, output to the log.
int run_argv(const char *const argv[]);

// A shell script that needs the shell (redirection into sysfs, `||`, loops),
// with the values that vary passed as its positional parameters -- "$1", "$2"
// in the script -- instead of being pasted into its text. `args` is
// NULL-terminated and may be NULL.
int run_shell(const char *script, const char *const args[], bool quiet);

// What `echo text > path` does, without a shell: the whole of `text` written
// to an existing file (a sysfs or configfs node, typically), which is not
// created. False, with errno set, when it could not be opened or written.
bool write_text_file(const char *path, const char *text);

#endif
