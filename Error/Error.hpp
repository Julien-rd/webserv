#pragma once

// Errors of the calls that set up the listening sockets. errno is only read for these
// (socket, setsockopt, bind, listen, epoll_ctl, close), never after read/recv/write/send.
enum ErrorType {
    ERR_SOCKET,
    ERR_SETSOCKOPT,
    ERR_EPOLL_CTL,
    ERR_BIND,
    ERR_LISTEN,
    ERR_CLOSE
};

class Error {
  public:
    void error_msg(ErrorType type);
};
