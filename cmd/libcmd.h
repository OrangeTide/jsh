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

#endif /* LIBCMD_H */
