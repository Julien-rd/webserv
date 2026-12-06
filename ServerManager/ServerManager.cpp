#include "ServerManager.hpp"

#include "../Logger/Logger.hpp"
#include "../Session/SessionManager.hpp"
#include "../Utils/Macros.hpp"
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

// One listening socket per ip:port of the configuration (see t_listenGroup). If any of
// them cannot be opened (port taken by another program, ...) the server does not start:
// running with only part of the configuration would hide the problem.
bool ServerManager::startServers(void) {
    for (size_t i = 0; i < _config.listenGroups.size(); ++i) {
        const t_listenGroup &group = _config.listenGroups[i];
        std::string          address = group.address.ip + ":" + group.address.port;
        t_serverContext      context = {
            _epfd, _config, i, _serverToClientsMap, _clients, _clientToServerMap};
        Server server(context);
        int    serverSocket;
        try {
            serverSocket = server.start();
        } catch (std::exception &e) {
            log(Level::ERROR, "cannot listen on " + address);
            return false;
        }
        addServerToMaps(serverSocket, server);
        std::string names;
        for (size_t j = 0; j < group.servers.size(); ++j) {
            const std::vector<std::string> &n = group.servers[j]->serverNames;
            names += j ? ", " : "";
            names += n.empty() ? "(no server_name)" : n[0];
            if (j == 0 && group.servers.size() > 1)
                names += " [default]";
        }
        log(Level::INFO, "listening on http://" + address + "  " + names);
    }
    return true;
}

bool ServerManager::init(void) {
    if (!startServers() || _servers.empty())
        return 1;
    return 0;
}

void pp_memcpy(void *dst, void *src, size_t len) {
    for (size_t i = 0; i < len; i++) {
        static_cast<unsigned char *>(dst)[i] = static_cast<unsigned char *>(src)[i];
    }
}

/**
 * @brief Once a second: closes idle connections (client_timeout), answers 408 to clients that
 *        stopped in the middle of a request, and closes clients that were drained long enough
 *        after an error response. Clients with a running CGI are left to the CGI timeout.
 */
void ServerManager::timeoutClients() {
    time_t now = time(NULL);
    if (now == _lastChecked)
        return;
    _lastChecked = now;
    IntSet toClose;
    for (std::map<int, Client>::iterator it = _clients.begin(); it != _clients.end(); ++it) {
        Client &client = it->second;
        if (client.getFd() == -1 || client.getCGI().isActive())
            continue;
        if (client.isDraining()) {
            if (now - client.getDrainSince() >= LINGER_TIMEOUT)
                toClose.insert(client.getFd());
            continue;
        }
        if (now - client.getLastActivity() < static_cast<time_t>(_config.clientTimeout))
            continue;
        if (client.requestInProgress() && !client.hasPendingResponse())
            client.sendTimeout();
        else
            toClose.insert(client.getFd());
    }
    for (IntSet::iterator it = toClose.begin(); it != toClose.end(); ++it)
        _servers.at(_clientToServerMap.at(*it)).closeConnection(*it);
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
    SessionManager::instance().expire(now);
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
