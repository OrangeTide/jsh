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

/*
 * A file's details, filled by portx_stat. This is richer than the shell's
 * port_filestat, which returns only a predicate bitmask for the test builtin.
 * It is in the extension seam because only the utilities (stat, ls -l) need it.
 */
enum {
    PORTX_T_OTHER = 0,
    PORTX_T_REG,        /* regular file */
    PORTX_T_DIR,        /* directory */
    PORTX_T_LNK,        /* symbolic link */
    PORTX_T_CHR,        /* character-special device */
    PORTX_T_BLK,        /* block-special device */
    PORTX_T_FIFO,       /* named pipe (FIFO) */
    PORTX_T_SOCK,       /* socket */
};

struct portx_stat {
    long size;          /* size in bytes */
    long mtime;         /* last modification, seconds since the epoch (UTC) */
    long nlink;         /* hard-link count, or 0 where the platform has none */
    unsigned mode;      /* permission bits, the low nine (rwxrwxrwx) */
    int type;           /* one of the PORTX_T_* values */
};

/* Fill st for path, not following a final symbolic link (so a link reports as
 * a link). Returns 0 on success, <0 if path cannot be examined. A platform
 * without a given field leaves it a sensible default: 0 for a link count a
 * flat filesystem does not keep, a fixed mode where there are no permissions. */
int portx_stat(const char *path, struct portx_stat *st);

/* Pause for the given number of whole seconds, returning when they have
 * elapsed. A platform with no clock may return at once. */
void portx_sleep(unsigned seconds);

/*
 * The calls below back utilities that only some platforms can offer, so a
 * platform builds only the utilities it supports (the Makefile's per-platform
 * CMDS lists) and its platx file defines only those calls. touch works
 * everywhere; the links are POSIX and WASI; the ownership, permission and node
 * calls are POSIX only. A platx file that does not build a given utility need
 * not define its call.
 */

/* Create path if it is absent and set its modification time to now. Returns 0
 * on success, <0 on error. Every platform can do this. */
int portx_touch(const char *path);

/* Create a hard link newpath to oldpath. <0 on error. */
int portx_link(const char *oldpath, const char *newpath);

/* Create a symbolic link newpath holding the string target. <0 on error. */
int portx_symlink(const char *target, const char *newpath);

/* Set the low-nine permission bits of path. <0 on error. */
int portx_chmod(const char *path, unsigned mode);

/* Set the owner and group of path by numeric id; a negative id leaves that one
 * unchanged. <0 on error. Names are not resolved; the caller passes numbers. */
int portx_chown(const char *path, long uid, long gid);

/* Create a node: type is PORTX_T_FIFO, PORTX_T_CHR or PORTX_T_BLK, and major
 * and minor are used only for the two device types. <0 on error. */
int portx_mknod(const char *path, int type, int major, int minor);

#endif /* JSH_PORTX_H */
