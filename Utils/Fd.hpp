#pragma once

// Remembers the highest file descriptor this process has opened (sockets, pipes, epoll).
// A CGI child closes everything above stderr up to that number before execve(), so it
// never inherits other clients' sockets, the listening sockets or the epoll instance.
// (fcntl(F_SETFD, FD_CLOEXEC) would do the same, but the subject only allows F_SETFL.)
void trackFd(int fd);
int  highestFd(void);
