#pragma once
#include "../CGI/CGI.hpp"
#include "HttpRequest/HttpRequest.hpp"
#include "HttpResponse/HttpResponse.hpp"

#include <ctime>
#include <string>
#include <vector>

// One accepted connection: buffers what was received, parses requests one after the
// other (keep-alive, pipelining), answers them statically or through a CGI and sends the
// response back, one send() per epoll wakeup.
class Client {
  public:
    Client();

    void init(int epfd, const t_config *config, int sid, int clientFd,
              const std::string &remoteAddr);
    void reset();

    bool parseRecvBuffer(const char *data, size_t len);
    bool parsePending();
    bool sendResponse();
    void handleCGIOutput(int pipeReadFd);
    void handleCGIExit(int status);
    void abortCGI(int statusCode);
    void sendTimeout(void);  // 408 for a half-received request

    // state
    bool hasPendingResponse() const;
    bool requestInProgress() const;
    bool isDraining() const;

    // getters
    time_t getLastActivity() const;
    time_t getDrainSince() const;
    int    getFd() const;
    CGI   &getCGI();

    // setters
    void setLastActivity();

  private:
    int                  _fd;
    int                  _sid;
    int                  _epfd;
    const t_config      *_config;
    const t_listenGroup *_group;
    std::string          _remoteAddr;
    HttpRequest          _request;
    HttpResponse         _response;
    CGI                  _CGI;
    std::string          _recvBuffer;     // received, not yet consumed by the parser
    std::vector<char>    _fullResponse;   // queued response
    size_t               _bytesSent;
    size_t               _responseSize;
    bool                 _keepAlive;      // of the queued response
    bool                 _interim;        // the queued response is "100 Continue"
    bool                 _lingerOnClose;  // error before the request was read completely
    bool                 _draining;       // response sent, reading leftovers before close()
    time_t               _lastActivity;
    time_t               _drainSince;

    bool handleRequest();
    bool queueError(int statusCode);
    void queueResponse(const std::vector<char> &data, bool keepAlive);
    void queueCGIResponse(void);
    void prepareSession(std::string &sessionId, std::string &setCookie);
    std::vector<std::string> cgiEnv(const std::string &sessionId) const;
    bool updateEpoll(unsigned int events);
};
