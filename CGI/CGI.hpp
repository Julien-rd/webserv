#pragma once
#include "../CGI/CGIResponse.hpp"
#include "../Client/HttpRequest/HttpRequest.hpp"
#include "../Client/HttpResponse/HttpResponse.hpp"

#include <ctime>
#include <string>
#include <sys/types.h>
#include <vector>

// RESPONSE_READY and RESPONSE_ERR both mean "a response was built, send it".
enum status { RESPONSE_READY, RESPONSE_PENDING, RESPONSE_ERR };

/*
 * One CGI execution per client at a time. Lifecycle (nothing here ever blocks):
 *
 *   start()          forks; the child runs "interpreter script" in the script's directory
 *                    with stdin/stdout connected to two non-blocking pipes in our epoll.
 *   flushWriteBuffer writes the request body to the child's stdin on EPOLLOUT.
 *   buildResponse()  reads the child's stdout on EPOLLIN/EPOLLHUP until EOF.
 *   onExit()         is called by ServerManager::superviseCGIs(), which reaps every child
 *                    with waitpid(-1, WNOHANG) once per loop iteration.
 *   finalize()       builds the response once BOTH happened: EOF alone does not mean the
 *                    child is waitable yet (the kernel closes its fds before it turns into
 *                    a zombie), and an exit alone does not mean we read all the output.
 *   abort()          kills the child (timeout, read error) and builds an error page; the
 *                    zombie is still collected by superviseCGIs().
 */
class CGI {
  public:
    CGI();
    ~CGI(void);

    void init(HttpRequest *request, int clientFd, int epfd, unsigned int timeout);
    int  start(const UriResult &route, const std::vector<std::string> &extraEnv);
    int  buildResponse(int pipeReadFd);
    int  onExit(int status);
    int  abort(int statusCode);
    void terminate(void);
    void reset();
    void flushWriteBuffer(void);
    void closePostPipe(void);
    void setSession(const std::string &sessionId, const std::string &setCookieHeader);

    // state
    bool isActive(void) const;
    bool awaitingExit(void) const;
    bool timedOut(time_t now) const;

    // getters
    unsigned int       getIdentifier() const;
    pid_t              getPid(void) const;
    int                getReadFd(void) const;
    int                getPostFd(void) const;
    const CGIResponse &getResponse();

  private:
    HttpRequest             *_request;
    int                      _clientFd;
    int                      _epfd;
    unsigned int             _timeout;
    unsigned int             _CGIIdentifier;
    pid_t                    _CGIPid;
    std::string              _output;  // everything the child wrote to stdout
    CGIResponse              _CGIResponse;
    std::string              _sessionId;
    std::string              _setCookie;
    std::string              _interpreter;
    std::string              _scriptDir;   // the child chdir()s here ...
    std::string              _scriptFile;  // ... and runs this file name
    std::vector<std::string> _env;
    int                      _pipeFd[2];      // child's stdout
    int                      _postPipeFd[2];  // child's stdin
    size_t                   _writeOffset;
    std::vector<char>        _writeTotal;
    time_t                   _lastProgressTime;
    int                      _postRegisteredFd;
    int                      _readRegisteredFd;
    bool                     _active;      // child started, response not yet built
    bool                     _outputDone;  // EOF read on the child's stdout
    bool                     _exited;      // child reaped, _exitStatus is valid
    int                      _exitStatus;

    void buildEnv(const UriResult &route, const std::vector<std::string> &extraEnv);
    void execute(void);
    bool pipeIO(void);
    void closePipes(void);
    bool spawnProcess(void);
    bool addPipeToEpoll(void);
    void closeReadPipe(void);
    void killChild(void);
    void recordExit(int status);
    int  finalize(void);
};
