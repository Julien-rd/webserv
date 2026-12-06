#include "Poller.hpp"

#include "../Logger/Logger.hpp"
#include "../Utils/Fd.hpp"

#include <cerrno>
#include <unistd.h>

#define MAX_EVENTS 2048

Poller::Poller(void) : _epfd(-1), _readyEventsCount(0) { _triggeredEvents.resize(MAX_EVENTS); }

Poller::~Poller(void) {
    if (_epfd != -1) {
        close(_epfd);
    }
}

bool Poller::createEpoll(void) {
    _epfd = epoll_create(1);
    if (_epfd == -1) {
        log(Level::ERROR, "epoll_create: " + std::string(strerror(errno)));
        return 1;
    }
    trackFd(_epfd);
    return 0;
}

int Poller::epollWait(int timeoutMs) {
    _readyEventsCount = epoll_wait(_epfd, _triggeredEvents.data(), MAX_EVENTS, timeoutMs);
    if (_readyEventsCount == -1) {
        if (errno == EINTR)
            return 0;
        log(Level::ERROR, "epoll_wait: " + std::string(strerror(errno)));
        return -1;
    }
    return _readyEventsCount;
}

std::vector<epoll_event> &Poller::getTriggeredEventsRef(void) { return _triggeredEvents; }

int &Poller::getReadyEventsCountRef(void) { return _readyEventsCount; }

int Poller::getEpfd() const { return _epfd; }
