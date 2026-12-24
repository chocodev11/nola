#pragma once

#include <fcntl.h>
#include <io.h>

#define O_DIRECTORY 0

inline int fsync(int fd) {
    return _commit(fd);
}
