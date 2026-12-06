#include "Client.hpp"

#include "../CGI/CGI.hpp"
#include "../Logger/Logger.hpp"
#include "../Session/SessionManager.hpp"
#include "../Utils/Macros.hpp"
#include "HttpRequest/HttpRequest.hpp"
#include "HttpResponse/HttpResponse.hpp"

#include <cstring>
#include <ctime>
#include <sstream>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/types.h>

Client::Client()
        : _fd(-1)
        , _sid(-1)
        , _epfd(-1)
        , _config(NULL)
        , _group(NULL)
        , _bytesSent(0)
        , _responseSize(0)
        , _keepAlive(true)
        , _interim(false)
        , _lingerOnClose(false)
        , _draining(false)
        , _lastActivity(0)
        , _drainSince(0) {}

void Client::init(int epfd, const t_config *config, int sid, int clientFd,
                  const std::string &remoteAddr) {
    _config = config;
    _group = &config->listenGroups.at(sid);
    _epfd = epfd;
    _sid = sid;
    _fd = clientFd;
    _remoteAddr = remoteAddr;
    _bytesSent = 0;
    _responseSize = 0;
    _request.init(_group);
    _response.reset();
    _CGI.init(&_request, _fd, _epfd, config->cgiTimeout);
    setLastActivity();
}

void Client::reset() {
    _CGI.reset();  // kills a running CGI and closes its pipes
    _fd = -1;
    _request.reset();
    _response.reset();
    _recvBuffer.clear();
    _fullResponse.clear();
    _bytesSent = 0;
    _responseSize = 0;
    _interim = false;
    _lingerOnClose = false;
    _draining = false;
}

/* ================================ receiving ================================ */

bool Client::parseRecvBuffer(const char *data, size_t len) {
    if (_draining)  // error response already sent: read and forget until the peer closes
        return true;
    if (_recvBuffer.size() + len > MAX_BACKLOG) {  // only grows while we are busy answering
        log(Level::WARNING, "client sends faster than it reads its responses: closing");
        return false;
    }
    _recvBuffer.append(data, len);
    return parsePending();
}

// Feeds buffered bytes to the request parser. Called after every recv() and after every
// response, so pipelined requests are picked up. The parser consumes what it reads; only
// the start of the next pipelined request stays in _recvBuffer.
bool Client::parsePending() {
    if (_responseSize > 0 || _CGI.isActive() || _draining || _recvBuffer.empty())
        return true;
    int ret = _request.parseHttpRequest(_recvBuffer, 0);
    _recvBuffer.erase(0, _request.getBytesRead());
    if (ret == 1)
        return queueError(_request.getStatusCode() >= 400 ? _request.getStatusCode() : 400);
    if (_request.takeContinue()) {  // headers OK, body size OK: "go on, send the body"
        static const char cont[] = "HTTP/1.1 100 Continue\r\n\r\n";
        queueResponse(std::vector<char>(cont, cont + sizeof(cont) - 1), true);
        _interim = true;
        return true;
    }
    if (_request.parsingDone() == false)
        return true;
    return handleRequest();
}

bool Client::handleRequest() {
    std::string sessionId;
    std::string setCookie;
    prepareSession(sessionId, setCookie);

    _response.reset();
    UriResult route = _response.route(_request);
    if (route.action == ACTION_CGI) {
        _CGI.setSession(sessionId, setCookie);
        int code = _CGI.start(route, cgiEnv(sessionId));
        if (code == 0)
            return true;  // the response is queued by handleCGIOutput()/handleCGIExit()
        _CGI.reset();
        route.httpCode = code;
        route.action = ACTION_ERROR;
    }
    if (!setCookie.empty())
        _response.addHeader(setCookie);
    _response.respond(_request, route);
    queueResponse(_response.getFullResponse(), _response.keepConnection());
    return true;
}

// Every error answered before the request was read to its end (bad syntax, 413, ...)
// closes the connection, after draining what the client is still sending (see sendResponse).
bool Client::queueError(int statusCode) {
    _request.setStatusCode(statusCode);
    _response.reset();
    _response.setConnection(false);
    _response.build(_request);
    queueResponse(_response.getFullResponse(), false);
    _lingerOnClose = true;
    return true;
}

void Client::sendTimeout(void) {
    log(Level::INFO, "client timed out in the middle of a request: 408");
    _CGI.reset();
    queueError(408);
    setLastActivity();
}

/* ================================ sessions ================================ */

// "session on;": find the session of the webserv_session cookie or start a new one.
void Client::prepareSession(std::string &sessionId, std::string &setCookie) {
    const t_location *location = _request.getLocation();
    if (!location || location->session != 1)
        return;
    SessionManager &sessions = SessionManager::instance();
    time_t          now = time(NULL);
    Session *session = sessions.find(SessionManager::idFromCookies(_request.getHeader("cookie")));
    if (!session) {
        session = &sessions.create(now);
        setCookie = SessionManager::cookieHeader(session->id);
    }
    session->lastSeen = now;
    ++session->requests;
    sessionId = session->id;
}

std::vector<std::string> Client::cgiEnv(const std::string &sessionId) const {
    std::vector<std::string> env;
    const t_server          *server = _request.getServer();
    std::string              host = _request.getHeader("host");
    host = host.substr(0, host.find(':'));
    if (host.empty())
        host = server->serverNames.empty() ? _group->address.ip : server->serverNames[0];
    env.push_back("SERVER_NAME=" + host);
    env.push_back("SERVER_PORT=" + _group->address.port);
    env.push_back("REMOTE_ADDR=" + _remoteAddr);

    Session *session = SessionManager::instance().find(sessionId);
    if (session) {
        std::ostringstream requests, created;
        requests << session->requests;
        created << session->created;
        std::string data;
        for (std::map<std::string, std::string>::const_iterator it = session->data.begin();
             it != session->data.end();
             ++it)
            data += (data.empty() ? "" : "&") + percentEncodePath(it->first) + "=" +
                    percentEncodePath(it->second);
        env.push_back("SESSION_ID=" + session->id);
        env.push_back("SESSION_REQUESTS=" + requests.str());
        env.push_back("SESSION_CREATED=" + created.str());
        env.push_back("SESSION_DATA=" + data);
    }
    return env;
}

/* ================================ CGI ================================ */

void Client::handleCGIOutput(int pipeReadFd) {
    if (_CGI.buildResponse(pipeReadFd) != RESPONSE_PENDING)
        queueCGIResponse();
}

void Client::handleCGIExit(int status) {
    if (_CGI.onExit(status) != RESPONSE_PENDING)
        queueCGIResponse();
}

void Client::abortCGI(int statusCode) {
    _CGI.abort(statusCode);
    queueCGIResponse();
}

void Client::queueCGIResponse(void) {
    const CGIResponse &response = _CGI.getResponse();
    queueResponse(response.getFullResponse(), response.keepConnection());
    _CGI.reset();
}

/* ================================ sending ================================ */

void Client::queueResponse(const std::vector<char> &data, bool keepAlive) {
    _fullResponse = data;
    _responseSize = data.size();
    _bytesSent = 0;
    _keepAlive = keepAlive;
    _interim = false;
    _lingerOnClose = false;
    updateEpoll(EPOLLIN | EPOLLOUT);
}

// One send() per call. -1 and 0 both end the connection (no errno check after send()).
bool Client::sendResponse() {
    if (_responseSize == 0)
        return updateEpoll(EPOLLIN);
    ssize_t n = send(_fd, &_fullResponse[_bytesSent], _responseSize - _bytesSent, 0);
    if (n <= 0)
        return false;
    _bytesSent += n;
    if (_bytesSent != _responseSize)
        return true;

    bool keepAlive = _keepAlive;
    bool interim = _interim;
    _fullResponse.clear();
    _bytesSent = 0;
    _responseSize = 0;
    _interim = false;
    if (interim)  // "100 Continue" is out: keep reading the same request's body
        return updateEpoll(EPOLLIN);
    _request.reset();
    _response.reset();
    if (!keepAlive) {
        if (!_lingerOnClose)
            return false;
        // close() with unread request bytes would make the kernel send a RST, and the client
        // could lose our error page. Read until the client closes (or LINGER_TIMEOUT).
        _draining = true;
        _drainSince = time(NULL);
        _recvBuffer.clear();
    }
    return updateEpoll(EPOLLIN);
}

bool Client::updateEpoll(unsigned int events) {
    struct epoll_event ev;
    std::memset(&ev, 0, sizeof(ev));
    ev.events = events;
    ev.data.fd = _fd;
    if (epoll_ctl(_epfd, EPOLL_CTL_MOD, _fd, &ev) == -1) {
        log(Level::WARNING, "epoll_ctl MOD failed");
        return false;
    }
    return true;
}

/* ================================ accessors ================================ */

bool Client::hasPendingResponse() const { return _responseSize > 0; }
bool Client::requestInProgress() const { return !_recvBuffer.empty() || !_request.isEmpty(); }
bool Client::isDraining() const { return _draining; }

void   Client::setLastActivity() { time(&_lastActivity); }
time_t Client::getLastActivity() const { return _lastActivity; }
time_t Client::getDrainSince() const { return _drainSince; }
int    Client::getFd() const { return _fd; }
CGI   &Client::getCGI() { return _CGI; }
