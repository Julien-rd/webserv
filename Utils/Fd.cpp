#include "Fd.hpp"

static int g_highestFd = 2;

void trackFd(int fd) {
    if (fd > g_highestFd)
        g_highestFd = fd;
}

int highestFd(void) { return g_highestFd; }
