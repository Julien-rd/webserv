#include "Error.hpp"

#include <cerrno>
#include <cstring>
#include <iostream>

static void custom_perror(const char *spec, const char *errnoMsg) {
    std::cerr << spec << errnoMsg << "\n";
}

void Error::error_msg(ErrorType type) {
    switch (type) {
    case ERR_SOCKET:
        custom_perror("socket: ", strerror(errno));
        break;
    case ERR_SETSOCKOPT:
        custom_perror("setsockopt: ", strerror(errno));
        break;
    case ERR_EPOLL_CTL:
        custom_perror("epoll_ctl: ", strerror(errno));
        break;
    case ERR_BIND:
        custom_perror("bind: ", strerror(errno));
        break;
    case ERR_LISTEN:
        custom_perror("listen: ", strerror(errno));
        break;
    case ERR_CLOSE:
        custom_perror("close: ", strerror(errno));
        break;
    }
}
