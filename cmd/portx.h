/* portx.h : the extension seam for the cmd/ utilities */

/*
 * The utilities reach the operating system the same way jsh does, through a
 * seam one plat file implements per platform. Most of what they need is already
 * in ../port.h, the shell's seam (byte and descriptor I/O, opening files,
 * reading directories, the environment, the working directory, removing a
 * file), and a utility simply calls those port_* functions.
 *
 * This header is the small remainder the shell itself never needs, so it does
 * not belong in port.h: creating a directory, renaming a file, and (as the
 * suite grows) a richer file-stat and a sleep. One platx-<name>.c implements
 * these portx_* functions for a platform, built alongside that platform's own
 * plat-<name>.c. A platform gains the utilities by writing platx-<name>.c; the
 * shell seam and the utilities' own source stay untouched.
 *
 * Keeping the two seams apart means growing the utilities never disturbs the
 * shell: a new utility that needs a new primitive adds it here and to each
 * platx file, not to port.h and the shell's plat files.
 */

#ifndef JSH_PORTX_H
#define JSH_PORTX_H

/* Create a directory named path. Returns 0 on success, <0 on error. */
int portx_mkdir(const char *path);

/* Rename oldpath to newpath, the move being within one filesystem. Returns 0
 * on success, <0 on error. */
int portx_rename(const char *oldpath, const char *newpath);

/* Remove the directory path, which must be empty. Returns 0 on success, <0 on
 * error (it is not a directory, is not empty, or does not exist). The shell's
 * port_remove unlinks a file and will not remove a directory, so this is the
 * utilities' own. */
int portx_rmdir(const char *path);

#endif /* JSH_PORTX_H */
