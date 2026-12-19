/*-
 * Copyright (C) 1991	Andreas Voggeneder
 */
#include <string.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/path.h>

/* stat(name) for JADOS files: jfile.c */
int
fstat(int fildes, struct stat *stbuf)
{
    PATH *pp;
    if(fildes < 0 || fildes >= _NPATH || !((pp = &_path[fildes])->status & VALID)) {
        errno = EBADF;
        return -1;
    }
    memset(stbuf, 0, sizeof(*stbuf));
    stbuf->st_nlink = 1;
    if(pp->fops) {                                  /* JADOS file */
        stbuf->st_mode = S_IFREG | 0666;
        stbuf->st_size = pp->fops->size(pp);
        stbuf->st_blksize = 1024;
        stbuf->st_blocks = (stbuf->st_size + 1023) / 1024 * 2;
    } else
        stbuf->st_mode = S_IFCHR;
    return 0;
}
