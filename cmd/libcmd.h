/* libcmd.h : small shared helpers for the cmd/ utilities */

#ifndef LIBCMD_H
#define LIBCMD_H

#include <stddef.h>     /* NULL, for the cmd_warn contract below */

/* The program's short name (the basename of argv[0]), for diagnostics. */
const char *cmd_basename(const char *argv0);

/* Write all n bytes of buf to fd through the seam, resuming a short write.
 * Returns 0 on success, -1 if a write fails. */
int cmd_writeall(int fd, const void *buf, long n);

/* Write a line "prog: msg arg" to standard error. arg may be NULL to omit it
 * and its leading space. */
void cmd_warn(const char *prog, const char *msg, const char *arg);

/* Copy every byte from fd in to fd out until the input ends. Returns 0 on
 * success, -1 on a read or write error. */
int cmd_copy(int in, int out);

/*
 * A buffered reader over a descriptor, so a utility reads bytes or lines
 * through the seam without assuming stdio buffering (the shell reads its own
 * input the same way). Declare one on the stack and cmd_in_init it.
 */
struct cmd_in {
    int fd;
    int pos, len;
    char buf[4096];
};

/* Prepare in to read from descriptor fd. */
void cmd_in_init(struct cmd_in *in, int fd);

/* The next byte as 0..255, -1 at end of input, or -2 on a read error. */
int cmd_getc(struct cmd_in *in);

/* Read a line, without its newline, from in into buf: at most cap-1 bytes,
 * null-terminated. Returns the length, -1 at end of input, or -2 on a read
 * error. A line longer than cap-1 is truncated and the overflow discarded. */
int cmd_getline(struct cmd_in *in, char *buf, int cap);

/* Format a ten-character mode string into out (which must hold 11 bytes), like
 * "drwxr-xr-x": a type character (from a PORTX_T_* value) and nine permission
 * bits. */
void cmd_fmt_mode(int type, unsigned perm, char *out);

/* Format epoch seconds (UTC) as "YYYY-MM-DD HH:MM" into buf. Returns the
 * length written. */
int cmd_fmt_time(long epoch, char *buf, int cap);

#endif /* LIBCMD_H */
