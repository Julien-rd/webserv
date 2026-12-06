#pragma once
#include "../Client/Client.hpp"
#include "../ConfigParser/Structs.hpp"
#include "../Error/Error.hpp"
#include "../Utils/structs/ServerStructs.hpp"
#include "../Utils/typedefs.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <vector>

#define RECV_BUFFER_SIZE 65536

typedef enum e_mapOperation { ADD, REMOVE } e_mapOperation;

class Server : public Error {
  public:
    Server(t_serverContext context);
    Server(const Server &obj);
    ~Server(void);

    void closeConnection(int clientFd);
    void handleServerEvent(void);
    void resumeListening(time_t now);

    void handleClientEvent(int clientFd, unsigned int event);
    bool recvClientEvent(Client &client);

    int  start(void);

    // getters
    int getIdentifier(void) const;

  private:
    const t_config &_config;

    /* Attributes shared from Poller */
    int _epfd;

    /* Attributes shared from ServerManager  */
    int                    _sid;
    std::map<int, IntSet> &_serverToClientsMap;
    std::map<int, int>    &_clientToServerMap;
    std::map<int, Client> &_clients;

    /* Server's own attributes */
    int       _serverSocket;
    addrinfo *_addrInfo;
    time_t    _pausedSince;  // 0 while accepting; see pauseListening()

    void initServerSocket(void);
    void setServerSockAddr(void);
    void addSocketToEpoll(int socketFd);
    void bindAndListen(void);
    bool setToNonBlocking(int socketFd);
    void pauseListening(void);
    void updateClientsMap(e_mapOperation op, const int clientFd, const std::string &remoteAddr);
    void newClient(int clientFd, const std::string &remoteAddr);
    static std::string ipToString(unsigned long hostOrderIp);
};
