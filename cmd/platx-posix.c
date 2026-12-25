/* platx-posix.c : the POSIX implementation of the cmd/ extension seam */

/* mknod, makedev and the S_IF* file-type macros are XSI/default-source
 * extensions, hidden under the strict _POSIX_C_SOURCE the suite builds with;
 * ask for them before any header is included. */
#define _XOPEN_SOURCE 700
#define _DEFAULT_SOURCE 1

#include "portx.h"

#include <stdio.h>          /* rename, fopen */
#include <sys/stat.h>       /* mkdir, chmod, mknod */
#include <sys/sysmacros.h>  /* makedev */
#include <unistd.h>         /* rmdir, link, symlink, chown */
#include <utime.h>          /* utime */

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

int
portx_chmod(const char *path, unsigned mode)
{
    return chmod(path, (mode_t)(mode & 0777));
}

int
portx_chown(const char *path, long uid, long gid)
{
    return chown(path, (uid_t)uid, (gid_t)gid);
}

int
portx_mknod(const char *path, int type, int major, int minor)
{
    mode_t m;
    dev_t dev = 0;

    switch (type) {
    case PORTX_T_FIFO: m = S_IFIFO; break;
    case PORTX_T_CHR:  m = S_IFCHR; dev = makedev(major, minor); break;
    case PORTX_T_BLK:  m = S_IFBLK; dev = makedev(major, minor); break;
    default: return -1;
    }
    return mknod(path, m | 0666, dev);
}
