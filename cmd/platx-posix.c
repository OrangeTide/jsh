/* platx-posix.c : the POSIX implementation of the cmd/ extension seam */

#include "portx.h"

#include <stdio.h>      /* rename */
#include <sys/stat.h>   /* mkdir */
#include <unistd.h>     /* rmdir */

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
