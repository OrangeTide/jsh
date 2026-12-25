/* libcmd.h : small shared helpers for the cmd/ utilities */

#ifndef LIBCMD_H
#define LIBCMD_H

#include <stddef.h>     /* NULL, for the cmd_warn contract below */

/*
 * Redirectable standard descriptors, for the in-process applet build (jsh with
 * the utilities linked in, where the platform cannot spawn). A utility names
 * its ends through STDIN_FILENO / STDOUT_FILENO / STDERR_FILENO; normally those
 * are 0, 1 and 2. When CMD_REDIRECTABLE_FDS is set the build redefines them to
 * these variables instead, so the shell can point a utility at a pipe's
 * temporary file or a redirect target by setting the variable before the call,
 * without a dup2 the platform may not have. The utility sources are unchanged:
 * they still read and write STDOUT_FILENO and the rest. Left unset (the normal
 * build, and box.c), the macros keep their 0/1/2 meaning and these names do not
 * exist.
 */
#ifdef CMD_REDIRECTABLE_FDS
extern int cmd_fd_in, cmd_fd_out, cmd_fd_err;
#ifdef STDIN_FILENO
#undef STDIN_FILENO
#endif
#ifdef STDOUT_FILENO
#undef STDOUT_FILENO
#endif
#ifdef STDERR_FILENO
#undef STDERR_FILENO
#endif
#define STDIN_FILENO  cmd_fd_in
#define STDOUT_FILENO cmd_fd_out
#define STDERR_FILENO cmd_fd_err
#endif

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
