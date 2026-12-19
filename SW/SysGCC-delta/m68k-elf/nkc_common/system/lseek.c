/*-
 * Copyright (C) 1991	Andreas Voggeneder
 */
#include <sys/path.h>
#include <errno.h>

/* only JADOS files can be positioned, devices (ttys) return 0 */
long
lseek(int filedes, long position, int place)
{
    if(filedes < 0 || filedes >= _NPATH || !(_path[filedes].status & VALID)) {
        errno = EBADF;
        return -1;
    }
    if(_path[filedes].fops)
        return _path[filedes].fops->lseek(&_path[filedes], position, place);
    return 0;
}
