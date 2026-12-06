#include "ServerManager.hpp"

#include "../Logger/Logger.hpp"
#include "../Utils/structs/ServerStructs.hpp"

#include <cerrno>
#include <csignal>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <exception>
#include <fcntl.h>
#include <iostream>
#include <map>
#include <netinet/in.h>
#include <poll.h>
#include <sstream>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

ServerManager::ServerManager(const t_serverManagerContext &context)
        : _config(context.config)
        , _epfd(context.epfd)
        , _readyEventsCount(context.readyEventsCount)
        , _lastChecked(0)
        , _triggeredEvents(context.triggeredEvents)
        , _cgiAwaitingExit(false) {}

ServerManager::~ServerManager(void) {
    for (std::map<int, Client>::iterator it = _clients.begin(); it != _clients.end(); ++it) {
        it->second.getCGI().terminate();
        if (it->second.getFd() != -1)
            close(it->second.getFd());
    }
    for (std::map<int, Server>::iterator it = _servers.begin(); it != _servers.end(); it++)
        close(it->first);
}

void ServerManager::addServerToMaps(int serverSocket, Server &server) {
    _servers.insert(std::pair<int, Server>(serverSocket, server));
    _serverToClientsMap.insert(std::pair<int, IntSet>(serverSocket, IntSet()));
}

void ServerManager::startServers(void) {
    int serverSocket;

    for (size_t i = 0; i < _config.servers.size(); ++i) {
        t_serverContext context = {
            _epfd, _config, i, _serverToClientsMap, _clients, _clientToServerMap};
        Server server(context);
        try {
            serverSocket = server.start();
        } catch (std::exception &e) {
            std::stringstream ss;
            ss << server.getIdentifier();
            std::string msg = "Couldn't start server _" + ss.str() + "_: " + e.what();
            log(Level::WARNING, msg);
            continue;
        }
        addServerToMaps(serverSocket, server);
        std::ostringstream ss;
        ss << "Server " << _servers.at(serverSocket).getIdentifier() << " started on "
           << _config.servers[server.getIdentifier()].ip << ":"
           << _config.servers[server.getIdentifier()].port << " (socket " << serverSocket << ")";
        log(Level::INFO, ss.str());
    }
}

bool ServerManager::init(void) {
    startServers();
    if (_servers.size() == 0) {
        log(Level::WARNING, "no servers were started");
        return 1;
    }
    return 0;
}

void pp_memcpy(void *dst, void *src, size_t len) {
    for (size_t i = 0; i < len; i++) {
        static_cast<unsigned char *>(dst)[i] = static_cast<unsigned char *>(src)[i];
    }
}

/**
 * @brief Disconnects clients that have been idle longer than TIMEOUT (in s).
 *
 * To avoid checking every client on every event, timeout checks are performed
 * at most once every TIMEOUT seconds. Timed-out client file descriptors are
 * collected first, then disconnected afterward.
 */
void ServerManager::timeoutClients() {
    time_t now = time(NULL);
    if (_lastChecked + _config.clientTimeout < now) {
        _lastChecked = now;
        IntSet toErase;
        for (std::map<int, Client>::iterator it = _clients.begin(); it != _clients.end(); ++it) {
            Client &client = it->second;
            int     fd = client.getFd();
            if (fd != -1 && client.getLastActivity() + _config.clientTimeout < now)
                toErase.insert(fd);
        }
        for (IntSet::iterator it = toErase.begin(); it != toErase.end(); ++it)
            _servers.at(_clientToServerMap.at(*it)).closeConnection(*it);
    }
}

/**
 * @brief Reaps finished CGI children and enforces the CGI timeout. Runs once per loop iteration.
 *
 * Every child is reaped here with waitpid(-1, WNOHANG), never with a blocking wait: a child whose
 * client is gone (timeout, disconnect, abort) was already sent SIGKILL and has no owner anymore,
 * so its exit status is just dropped. Children that still have an owner get their status
 * forwarded so the response can be built.
 */
void ServerManager::superviseCGIs(void) {
    int   status;
    pid_t pid;

    while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
        for (std::map<int, Client>::iterator it = _clients.begin(); it != _clients.end(); ++it) {
            if (it->second.getCGI().getPid() == pid) {
                it->second.handleCGIExit(status);
                break;
            }
        }
    }
    time_t now = time(NULL);
    for (std::map<int, Server>::iterator it = _servers.begin(); it != _servers.end(); ++it)
        it->second.resumeListening(now);
    _cgiAwaitingExit = false;
    for (std::map<int, Client>::iterator it = _clients.begin(); it != _clients.end(); ++it) {
        CGI &cgi = it->second.getCGI();
        if (!cgi.isActive())
            continue;
        if (cgi.timedOut(now))
            it->second.abortCGI(504);
        else if (cgi.awaitingExit())
            _cgiAwaitingExit = true;
    }
}

/**
 * @brief epoll_wait timeout. Short while a CGI closed its stdout but is not reaped yet, so its
 * response does not wait for the next unrelated event (or the 1 s idle tick).
 */
int ServerManager::pollTimeout(void) const { return _cgiAwaitingExit ? 5 : 1000; }

void ServerManager::loopReadyEvents(void) {
    timeoutClients();
    for (int i = 0; i < _readyEventsCount; ++i) {
        if (_triggeredEvents[i].data.u64 >> 32 == 0) {
            int fd = _triggeredEvents[i].data.fd;
            if (_servers.find(fd) != _servers.end()) {
                _servers.at(fd).handleServerEvent();
            } else if (_clientToServerMap.find(fd) != _clientToServerMap.end()) {
                _servers.at(_clientToServerMap[fd])
                    .handleClientEvent(fd, _triggeredEvents[i].events);
            }
        } else { /* is CGI's pipe fd */
            uint64_t u64 = _triggeredEvents[i].data.u64;
            uint32_t cgiId = static_cast<uint32_t>(u64 >> 32);
            int      clientFd = static_cast<int>(static_cast<uint16_t>((u64 >> 16) & 0xFFFF));
            int      pipeFd = static_cast<int>(static_cast<uint16_t>(u64 & 0xFFFF));
            uint32_t events = _triggeredEvents[i].events;

            // A CGI's pipes are closed together with its client or when its response is built,
            // so an event that no longer matches a live CGI is stale (left over from earlier in
            // this batch). Its fd number may already belong to someone else: ignore, don't close.
            std::map<int, Client>::iterator it = _clients.find(clientFd);
            if (it == _clients.end() || it->second.getCGI().getIdentifier() != cgiId)
                continue;
            Client &client = it->second;
            CGI    &cgi = client.getCGI();

            if (cgi.getReadFd() == pipeFd) {
                if (events & (EPOLLIN | EPOLLHUP | EPOLLERR))
                    client.handleCGIOutput(pipeFd);
            } else if (cgi.getPostFd() == pipeFd) {
                if (events & (EPOLLHUP | EPOLLERR))
                    cgi.closePostPipe();  // child closed its stdin or exited
                else if (events & EPOLLOUT)
                    cgi.flushWriteBuffer();
            }
        }
    }
    superviseCGIs();
}
