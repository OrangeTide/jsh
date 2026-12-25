/* platx-dos.c : the DOS (Open Watcom) implementation of the cmd/ extension seam */

#include "portx.h"

#include <direct.h>     /* mkdir, rmdir */
#include <stdio.h>      /* rename, fopen */
#include <sys/stat.h>   /* stat */
#include <unistd.h>     /* sleep */
#include <utime.h>      /* utime */

int
portx_mkdir(const char *path)
{
    return mkdir(path);     /* Open Watcom's mkdir takes only the path on DOS */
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

    if (stat(path, &s) != 0)
        return -1;
    st->size = (long)s.st_size;
    st->mtime = (long)s.st_mtime;
    st->nlink = (long)s.st_nlink;
    st->mode = (unsigned)(s.st_mode & 0777);
    if (S_ISDIR(s.st_mode))
        st->type = PORTX_T_DIR;
    else if (S_ISCHR(s.st_mode))
        st->type = PORTX_T_CHR;
    else if (S_ISFIFO(s.st_mode))
        st->type = PORTX_T_FIFO;
    else if (S_ISREG(s.st_mode))
        st->type = PORTX_T_REG;
    else
        st->type = PORTX_T_OTHER;
    return 0;
}

void
portx_sleep(unsigned seconds)
{
    sleep(seconds);
}

int
portx_touch(const char *path)
{
    FILE *f = fopen(path, "ab");     /* create if absent, do not truncate */

    if (f != NULL)
        fclose(f);
    return utime(path, NULL);        /* set atime and mtime to now */
}
