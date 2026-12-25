/* platx-wasi.c : the WASI implementation of the cmd/ extension seam */

/*
 * wasi-libc is a POSIX subset and supplies these same calls (mkdir, rename,
 * rmdir, lstat and sleep), so this mirrors platx-posix.c. It is a separate file
 * because the suite gains a platform by its own platx-<name>.c, built alongside
 * that platform's plat-<name>.c; here plat-wasi.c already provides the shell
 * seam (including the directory reader, since the WASI build globs), and this
 * adds only the extension seam the utilities need.
 */

#include "portx.h"

#include <stdio.h>      /* rename, fopen */
#include <sys/stat.h>   /* mkdir, lstat */
#include <unistd.h>     /* rmdir, sleep, link, symlink */
#include <utime.h>      /* utime */

int
portx_mkdir(const char *path)
{
    return mkdir(path, 0777);
}

int
portx_rename(const char *oldpath, const char *newpath)
{
    return rename(oldpath, newpath);
}

int
portx_rmdir(const char *path)
{
    return rmdir(path);
}

int
portx_stat(const char *path, struct portx_stat *st)
{
    struct stat s;

    if (lstat(path, &s) < 0)
        return -1;
    st->size = (long)s.st_size;
    st->mtime = (long)s.st_mtime;
    st->nlink = (long)s.st_nlink;
    st->mode = (unsigned)(s.st_mode & 0777);
    if (S_ISREG(s.st_mode))
        st->type = PORTX_T_REG;
    else if (S_ISDIR(s.st_mode))
        st->type = PORTX_T_DIR;
    else if (S_ISLNK(s.st_mode))
        st->type = PORTX_T_LNK;
    else if (S_ISCHR(s.st_mode))
        st->type = PORTX_T_CHR;
    else if (S_ISBLK(s.st_mode))
        st->type = PORTX_T_BLK;
    else if (S_ISFIFO(s.st_mode))
        st->type = PORTX_T_FIFO;
    else if (S_ISSOCK(s.st_mode))
        st->type = PORTX_T_SOCK;
    else
        st->type = PORTX_T_OTHER;
    return 0;
}

void
portx_sleep(unsigned seconds)
{
    /* sleep returns the seconds left if a signal cut it short; finish them. */
    while (seconds > 0)
        seconds = sleep(seconds);
}

int
portx_touch(const char *path)
{
    FILE *f = fopen(path, "ab");     /* create if absent, do not truncate */

    if (f != NULL)
        fclose(f);
    return utime(path, NULL);        /* set atime and mtime to now */
}

int
portx_link(const char *oldpath, const char *newpath)
{
    return link(oldpath, newpath);
}

int
portx_symlink(const char *target, const char *newpath)
{
    return symlink(target, newpath);
}
