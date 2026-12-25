/* platx-win32.c : the Win32 implementation of the cmd/ extension seam */

#include "portx.h"

#include <windows.h>    /* Sleep */
#include <direct.h>     /* _mkdir, _rmdir */
#include <stdio.h>      /* rename, fopen */
#include <sys/stat.h>   /* _stat */
#include <sys/utime.h>  /* _utime / utime */

int
portx_mkdir(const char *path)
{
    return _mkdir(path);
}

int
portx_rename(const char *oldpath, const char *newpath)
{
    return rename(oldpath, newpath);
}

int
portx_rmdir(const char *path)
{
    return _rmdir(path);
}

int
portx_stat(const char *path, struct portx_stat *st)
{
    struct _stat s;

    if (_stat(path, &s) != 0)
        return -1;
    st->size = (long)s.st_size;
    st->mtime = (long)s.st_mtime;
    st->nlink = (long)s.st_nlink;
    st->mode = (unsigned)(s.st_mode & 0777);
    /* Windows has no symbolic links, sockets or fifos in the stat sense. */
    if (s.st_mode & _S_IFDIR)
        st->type = PORTX_T_DIR;
    else if (s.st_mode & _S_IFCHR)
        st->type = PORTX_T_CHR;
    else if (s.st_mode & _S_IFREG)
        st->type = PORTX_T_REG;
    else
        st->type = PORTX_T_OTHER;
    return 0;
}

void
portx_sleep(unsigned seconds)
{
    Sleep(seconds * 1000u);
}

int
portx_touch(const char *path)
{
    FILE *f = fopen(path, "ab");     /* create if absent, do not truncate */

    if (f != NULL)
        fclose(f);
    return utime(path, NULL);        /* set atime and mtime to now */
}
