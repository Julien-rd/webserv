#include "Server.hpp"

#include "../Error/Error.hpp"
#include "../Logger/Logger.hpp"
#include "../Utils/Fd.hpp"
#include "../Utils/Macros.hpp"

#include <cstring>
#include <ctime>
#include <exception>
#include <fcntl.h>
#include <iostream>
#include <netdb.h>
#include <sstream>
#include <string>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

Server::Server(t_serverContext context)
        : _config(context.config)
        , _epfd(context.epfd)
        , _sid(context.sid)
        , _serverToClientsMap(context.serverToClientsMap)
        , _clientToServerMap(context.clientToServerMap)
        , _clients(context.clients)
        , _serverSocket(-1)
        , _addrInfo(NULL)
        , _pausedSince(0) {}

Server::Server(const Server &obj)
        : _config(obj._config)
        , _epfd(obj._epfd)
        , _sid(obj._sid)
        , _serverToClientsMap(obj._serverToClientsMap)
        , _clientToServerMap(obj._clientToServerMap)
        , _clients(obj._clients)
        , _serverSocket(obj._serverSocket)
        , _addrInfo(NULL)
        , _pausedSince(obj._pausedSince) {}

Server::~Server(void) {
    if (_addrInfo)
        freeaddrinfo(_addrInfo);
}

void Server::closeClientFds(void) {
    int fd;

    for (std::map<int, Client>::iterator it = _clients.begin(); it != _clients.end(); it++) {
        fd = it->second.getFd();
        if (fd != -1)
            close(fd);
    }
}

void Server::updateClientsMap(e_mapOperation op, const int clientFd) {
    switch (op) {
    case ADD: {
        _clientToServerMap.insert(std::pair<int, int>(clientFd, _serverSocket));
        Client &client = _clients[clientFd];
        client.init(_epfd, &_config, _sid, clientFd);
        _serverToClientsMap.at(_serverSocket).insert(clientFd);
        break;
    }
    case REMOVE:
        _clientToServerMap.erase(clientFd);
        _clients.at(clientFd).reset();
        _clients.erase(clientFd);
        _serverToClientsMap.at(_serverSocket).erase(clientFd);
    }
}

void Server::closeConnection(int clientFd) {
    int postFd = _clients.at(clientFd).getCGI().getPostFd();
    if (postFd != -1) {
        epoll_ctl(_epfd, EPOLL_CTL_DEL, postFd, NULL);
        close(postFd);
        _clients.at(clientFd).getCGI().setPostFd(-1);
    }
    int readFd = _clients.at(clientFd).getCGI().getReadFd();
    if (readFd != -1) {
        epoll_ctl(_epfd, EPOLL_CTL_DEL, readFd, NULL);
        close(readFd);
        _clients.at(clientFd).getCGI().setReadFd(-1);
    }
    updateClientsMap(REMOVE, clientFd);
    std::stringstream ss;
    ss << "Server " << _sid << " closed connection with Client " << clientFd;
    log(Level::INFO, ss.str());
    if (epoll_ctl(_epfd, EPOLL_CTL_DEL, clientFd, NULL) == -1) {
        error_msg(ERR_EPOLL_CTL);
        return;
    }
    if (close(clientFd) == -1)
        error_msg(ERR_CLOSE);
    return;
}

bool Server::setToNonBlocking(int socketFd) {
    if (fcntl(socketFd, F_SETFL, O_NONBLOCK) == -1) {
        log(Level::WARNING, "fcntl(O_NONBLOCK) failed on a client socket");
        return false;
    }
    return true;
}

void Server::initServerSocket(void) {
    _serverSocket = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (_serverSocket == -1) {
        error_msg(ERR_SOCKET);
        throw std::exception();
    }
    trackFd(_serverSocket);
    int opt = 1;
    if (setsockopt(_serverSocket, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) == -1) {
        error_msg(ERR_SETSOCKOPT);
        throw std::exception();
    }
}

void Server::setServerSockAddr(void) {
    addrinfo hints = {0, 0, 0, 0, 0, 0, 0, 0};
    int      res;

    hints.ai_socktype = SOCK_STREAM;
    hints.ai_family = AF_UNSPEC;
    hints.ai_flags = AI_NUMERICHOST;
    res = getaddrinfo(
        _config.servers[_sid].ip.c_str(), _config.servers[_sid].port.c_str(), &hints, &_addrInfo);
    if (res) {
        // throw std::runtime_error(std::string("gettaddrinfo() failed: ") +
        //                          gai_strerror(res));
        throw std::exception();
    }
}

void Server::addSocketToEpoll(int socketFd) {
    struct epoll_event ev;
    ev.events = EPOLLIN;
    // ev.data.ptr = 0;
    ev.data.u64 = 0;
    ev.data.fd = socketFd;
    if (epoll_ctl(_epfd, EPOLL_CTL_ADD, socketFd, &ev) == -1) {
        error_msg(ERR_EPOLL_CTL);
        throw std::exception();
    }
}

void Server::bindAndListen(void) {
    if (bind(_serverSocket, _addrInfo->ai_addr, _addrInfo->ai_addrlen) == -1) {
        error_msg(ERR_BIND);
        throw std::exception();
    }
    if (listen(_serverSocket, SOMAXCONN) == -1) {  // TODO hardocded 20?
        error_msg(ERR_LISTEN);
        throw std::exception();
    }
}

int Server::start(void) {
    try {
        initServerSocket();
        setServerSockAddr();
        bindAndListen();
        addSocketToEpoll(_serverSocket);
    } catch (...) {
        if (_serverSocket != -1) {
            close(_serverSocket);
            _serverSocket = -1;
        }
        throw;
    }
    return _serverSocket;
}

void Server::newClient(int clientFd) {
    trackFd(clientFd);
    if (!setToNonBlocking(clientFd)) {
        close(clientFd);
        return;
    }
    updateClientsMap(ADD, clientFd);
    addSocketToEpoll(clientFd);
    std::stringstream ss;
    ss << "Server " << _sid << " accepted a new Client " << clientFd;
    log(Level::INFO, ss.str());
}

// Accepts every pending connection. errno is not inspected: -1 simply ends the loop.
// If even the first accept() fails although epoll reported the socket readable, the
// process is most likely out of file descriptors (EMFILE); the socket would stay
// readable and the loop would spin, so the listener is paused for a second instead.
// It is also paused while max_clients connections are open.
void Server::handleServerEvent(void) {
    for (int accepted = 0;; ++accepted) {
        if (_clients.size() >= _config.maxClients) {
            pauseListening();
            return;
        }
        int clientFd = accept(_serverSocket, NULL, NULL);
        if (clientFd == -1) {
            if (accepted == 0)
                pauseListening();
            return;
        }
        newClient(clientFd);
    }
}

void Server::pauseListening(void) {
    if (_pausedSince)
        return;
    struct epoll_event ev;
    std::memset(&ev, 0, sizeof(ev));
    ev.events = 0;
    ev.data.fd = _serverSocket;
    if (epoll_ctl(_epfd, EPOLL_CTL_MOD, _serverSocket, &ev) == 0) {
        _pausedSince = time(NULL);
        log(Level::WARNING, "accept() failed or client limit reached: pausing the listener");
    }
}

// Called once per loop iteration by ServerManager.
void Server::resumeListening(time_t now) {
    if (!_pausedSince || now <= _pausedSince || _clients.size() >= _config.maxClients)
        return;
    struct epoll_event ev;
    std::memset(&ev, 0, sizeof(ev));
    ev.events = EPOLLIN;
    ev.data.fd = _serverSocket;
    if (epoll_ctl(_epfd, EPOLL_CTL_MOD, _serverSocket, &ev) == 0)
        _pausedSince = 0;
}

// One recv() per call. -1 (error) and 0 (peer closed) both end the connection;
// errno is never looked at after recv().
bool Server::recvClientEvent(Client &client) {
    std::string recvBuffer(BUFFER_SIZE, '\0');
    ssize_t     bytesRead = recv(client.getFd(), &recvBuffer[0], BUFFER_SIZE, 0);

    if (bytesRead <= 0)
        return false;
    recvBuffer.resize(bytesRead);
    return client.parseRecvBuffer(recvBuffer);
}

void Server::handleClientEvent(int clientFd, unsigned int event) {
    Client &client = _clients.at(clientFd);

    if (event & (EPOLLHUP | EPOLLERR))
        return closeConnection(clientFd);
    client.setLastActivity();

    // Exactly one I/O call per client per epoll_wait: finish sending the queued response
    // first (one send()), otherwise read (one recv()). The other direction is served on the
    // next wakeup, epoll is level-triggered so nothing is lost.
    if ((event & EPOLLOUT) && client.hasPendingResponse()) {
        if (client.sendResponse() == false)
            return closeConnection(clientFd);
        if (client.parsePending() == false)  // a pipelined request may already be buffered
            return closeConnection(clientFd);
        return;
    }
    if (event & EPOLLIN) {
        if (recvClientEvent(client) == false)
            return closeConnection(clientFd);
        return;
    }
    if ((event & EPOLLOUT) && client.sendResponse() == false)  // nothing queued: back to EPOLLIN
        return closeConnection(clientFd);
}

int Server::getIdentifier(void) const { return _sid; }
