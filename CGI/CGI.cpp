#include "CGI.hpp"

#include "../Client/HttpRequest/HttpRequest.hpp"
#include "../Logger/Logger.hpp"
#include "../Utils/Fd.hpp"
#include "../Utils/Macros.hpp"
#include "CGIResponse.hpp"

#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <sstream>
#include <stdint.h>
#include <sys/epoll.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static uint32_t nextCGIIdentifier = 0;

CGI::CGI()
        : _request(NULL)
        , _clientFd(-1)
        , _epfd(-1)
        , _timeout(DEFAULT_CGI_TIMEOUT)
        , _CGIIdentifier(0)
        , _CGIPid(-1)
        , _writeOffset(0)
        , _lastProgressTime(0)
        , _postRegisteredFd(-1)
        , _readRegisteredFd(-1)
        , _active(false)
        , _outputDone(false)
        , _exited(false)
        , _exitStatus(0) {
    _pipeFd[0] = -1;
    _pipeFd[1] = -1;
    _postPipeFd[0] = -1;
    _postPipeFd[1] = -1;
}

CGI::~CGI(void) {}

void CGI::init(HttpRequest *request, int clientFd, int epfd, unsigned int timeout) {
    _request = request;
    _clientFd = clientFd;
    _epfd = epfd;
    _timeout = timeout;
}

void CGI::reset(void) {
    killChild();  // client went away (or response done): never leave a CGI running unattended
    closeReadPipe();
    closePostPipe();
    _active = false;
    _outputDone = false;
    _exited = false;
    _exitStatus = 0;
    _CGIIdentifier = 0;
    _CGIResponse.reset();
    _output.clear();
    _sessionId.clear();
    _setCookie.clear();
    _interpreter.clear();
    _scriptDir.clear();
    _scriptFile.clear();
    _env.clear();
}

void CGI::setSession(const std::string &sessionId, const std::string &setCookieHeader) {
    _sessionId = sessionId;
    _setCookie = setCookieHeader;
}

unsigned int       CGI::getIdentifier(void) const { return _CGIIdentifier; }
int                CGI::getReadFd(void) const { return _readRegisteredFd; }
int                CGI::getPostFd(void) const { return _postRegisteredFd; }
pid_t              CGI::getPid(void) const { return _CGIPid; }
bool               CGI::isActive(void) const { return _active; }
bool               CGI::awaitingExit(void) const { return _active && _outputDone && !_exited; }
const CGIResponse &CGI::getResponse() { return _CGIResponse; }

bool CGI::timedOut(time_t now) const {
    return _active && now - _lastProgressTime >= static_cast<time_t>(_timeout);
}

// The child runs in the script's directory, so an interpreter path relative to the directory
// webserv runs in is rewritten relative to the script's: "tools/x" from "www/cgi/" becomes
// "../../tools/x". Not possible when that directory is absolute or contains "..".
static bool rebaseFromDir(const std::string &dir, std::string &path) {
    if (path.empty() || path[0] == '/')
        return true;
    if (dir.empty() || dir[0] == '/')
        return false;
    std::string up;
    size_t      i = 0;
    while (i < dir.size()) {
        size_t end = dir.find('/', i);
        if (end == std::string::npos)
            end = dir.size();
        std::string segment = dir.substr(i, end - i);
        if (segment == "..")
            return false;
        if (!segment.empty() && segment != ".")
            up += "../";
        i = end + 1;
    }
    path = up + path;
    return true;
}

/**
 * @brief Starts the script of a route() result. Returns 0 once the child runs, otherwise
 *        the HTTP status to answer with (502 if the interpreter is missing, 500 otherwise).
 */
int CGI::start(const UriResult &route, const std::vector<std::string> &extraEnv) {
    log(Level::INFO, "CGI " + route.interpreter + " " + route.path);
    if (access(route.interpreter.c_str(), X_OK) != 0) {
        log(Level::WARNING, "CGI interpreter " + route.interpreter + " is not executable");
        return 502;
    }
    if (++nextCGIIdentifier > 65535)
        nextCGIIdentifier = 1;
    _CGIIdentifier = nextCGIIdentifier;
    _output.clear();
    _CGIResponse.reset();
    _interpreter = route.interpreter;
    size_t slash = route.path.rfind('/');
    _scriptDir = slash == std::string::npos ? "." : route.path.substr(0, slash + 1);
    _scriptFile = route.path.substr(slash + 1);
    if (!rebaseFromDir(_scriptDir, _interpreter)) {
        log(Level::WARNING, "CGI interpreter " + route.interpreter +
                                " is relative but the script directory is not: use an absolute path");
        return 502;
    }
    buildEnv(route, extraEnv);
    if (!pipeIO())
        return 500;
    if (!spawnProcess()) {
        killChild();  // spawnProcess() may have forked before failing
        _active = false;
        return 500;
    }
    return 0;
}

// Our ends of the pipes are non-blocking (fcntl F_SETFL O_NONBLOCK only). Nothing is marked
// close-on-exec: the child closes every inherited descriptor itself (see spawnProcess()).
bool CGI::pipeIO(void) {
    _pipeFd[0] = -1;
    _pipeFd[1] = -1;
    _postPipeFd[0] = -1;
    _postPipeFd[1] = -1;
    if (pipe(_pipeFd) == -1) {
        log(Level::WARNING, "CGI pipe failed");
        return false;
    }
    trackFd(_pipeFd[0]);
    trackFd(_pipeFd[1]);
    // stdin pipe for every request: a GET child reads EOF instead of the server's terminal.
    if (pipe(_postPipeFd) == -1) {
        log(Level::WARNING, "CGI stdin pipe failed");
        closePipes();
        return false;
    }
    trackFd(_postPipeFd[0]);
    trackFd(_postPipeFd[1]);
    if (fcntl(_pipeFd[0], F_SETFL, O_NONBLOCK) == -1 ||
        fcntl(_postPipeFd[1], F_SETFL, O_NONBLOCK) == -1) {
        log(Level::WARNING, "CGI fcntl failed");
        closePipes();
        return false;
    }
    return true;
}

void CGI::closePipes(void) {
    for (int i = 0; i < 2; ++i) {
        if (_pipeFd[i] != -1)
            close(_pipeFd[i]);
        if (_postPipeFd[i] != -1)
            close(_postPipeFd[i]);
        _pipeFd[i] = -1;
        _postPipeFd[i] = -1;
    }
}

bool CGI::spawnProcess(void) {
    pid_t pid = fork();
    if (pid == -1) {
        log(Level::WARNING, "fork() failed for CGI");
        closePipes();
        return false;
    }
    if (pid == 0) {
        // Child: stdin <- body pipe, stdout -> our pipe, stderr stays the server's.
        if (dup2(_postPipeFd[0], STDIN_FILENO) == -1 || dup2(_pipeFd[1], STDOUT_FILENO) == -1)
            _exit(1);
        for (int fd = 3; fd <= highestFd(); ++fd)  // sockets, epoll, other CGIs' pipes
            close(fd);
        signal(SIGPIPE, SIG_DFL);  // the server ignores SIGPIPE; SIG_IGN survives execve()
        if (chdir(_scriptDir.c_str()) == -1)  // relative paths in the script just work
            _exit(1);
        execute();
    }
    // From here on the child exists: it is killed by killChild() and reaped by
    // ServerManager::superviseCGIs(), whatever happens to this request.
    _CGIPid = pid;
    _active = true;
    _outputDone = false;
    _exited = false;
    _exitStatus = 0;
    time(&_lastProgressTime);
    close(_pipeFd[1]);
    close(_postPipeFd[0]);
    _pipeFd[1] = -1;
    _postPipeFd[0] = -1;
    _writeOffset = 0;
    _writeTotal = _request->getBody();
    if (_writeTotal.empty()) {
        close(_postPipeFd[1]);  // nothing to send: the child reads EOF at once
    } else {
        _postRegisteredFd = _postPipeFd[1];
        struct epoll_event ev;
        std::memset(&ev, 0, sizeof(ev));
        ev.events = EPOLLOUT;
        ev.data.u64 = (static_cast<uint64_t>(_CGIIdentifier) << 32) |
                      (static_cast<uint64_t>(_clientFd) << 16) |
                      static_cast<uint64_t>(_postPipeFd[1]);
        if (epoll_ctl(_epfd, EPOLL_CTL_ADD, _postPipeFd[1], &ev) == -1) {
            close(_postPipeFd[1]);
            close(_pipeFd[0]);
            _postPipeFd[1] = -1;
            _pipeFd[0] = -1;
            _postRegisteredFd = -1;
            _writeTotal.clear();
            return false;
        }
    }
    _postPipeFd[1] = -1;
    if (!addPipeToEpoll()) {
        close(_pipeFd[0]);
        _pipeFd[0] = -1;
        return false;
    }
    return true;
}

// The epoll tag of a CGI pipe: identifier << 32 | client fd << 16 | pipe fd.
// Sockets are registered with 0 in the upper 32 bits, so ServerManager can tell them apart.
bool CGI::addPipeToEpoll(void) {
    struct epoll_event ev;
    std::memset(&ev, 0, sizeof(ev));
    ev.events = EPOLLIN;
    ev.data.u64 = (static_cast<uint64_t>(_CGIIdentifier) << 32) |
                  (static_cast<uint64_t>(_clientFd) << 16) | static_cast<uint64_t>(_pipeFd[0]);
    if (epoll_ctl(_epfd, EPOLL_CTL_ADD, _pipeFd[0], &ev) == -1) {
        log(Level::WARNING, "addPipeToEpoll() failed in CGI");
        return false;
    }
    _readRegisteredFd = _pipeFd[0];
    _pipeFd[0] = -1;
    return true;
}

void CGI::execute(void) {
    std::vector<char *> argv;
    std::vector<char *> envp;
    argv.push_back(const_cast<char *>(_interpreter.c_str()));
    argv.push_back(const_cast<char *>(_scriptFile.c_str()));
    argv.push_back(NULL);
    for (size_t i = 0; i < _env.size(); ++i)
        envp.push_back(const_cast<char *>(_env[i].c_str()));
    envp.push_back(NULL);
    execve(_interpreter.c_str(), &argv[0], &envp[0]);
    _exit(1);  // execve() only returns on failure; the parent sees exit code 1 -> 502
}

// One write() per EPOLLOUT. -1 and 0 both stop feeding the child (no errno check).
void CGI::flushWriteBuffer(void) {
    if (_postRegisteredFd == -1)
        return;
    ssize_t n = 0;
    if (_writeOffset < _writeTotal.size())
        n = write(_postRegisteredFd, &_writeTotal[_writeOffset], _writeTotal.size() - _writeOffset);
    if (n > 0) {
        _writeOffset += static_cast<size_t>(n);
        time(&_lastProgressTime);
        if (_writeOffset < _writeTotal.size())
            return;
    }
    closePostPipe();  // all written (child sees EOF) or the child closed its stdin
}

void CGI::closePostPipe(void) {
    if (_postRegisteredFd != -1) {
        epoll_ctl(_epfd, EPOLL_CTL_DEL, _postRegisteredFd, NULL);
        close(_postRegisteredFd);
        _postRegisteredFd = -1;
    }
    _writeOffset = 0;
    _writeTotal.clear();
}

void CGI::closeReadPipe(void) {
    if (_readRegisteredFd == -1)
        return;
    epoll_ctl(_epfd, EPOLL_CTL_DEL, _readRegisteredFd, NULL);
    close(_readRegisteredFd);
    _readRegisteredFd = -1;
}

// One read() per EPOLLIN/EPOLLHUP. Only called after epoll reported the pipe readable, so
// -1 is a real error. No errno check after read() (forbidden by the subject).
int CGI::buildResponse(int pipeReadFd) {
    char    buf[BUFFER_SIZE];
    ssize_t bytesRead = read(pipeReadFd, buf, sizeof(buf));

    if (bytesRead > 0) {
        // The output is kept whole until EOF (for Content-Length). Without a limit, a script
        // that never stops writing takes all memory until the kernel kills webserv.
        if (_output.size() + static_cast<size_t>(bytesRead) > MAX_CGI_OUTPUT) {
            std::stringstream ss;
            ss << "CGI output is larger than " << MAX_CGI_OUTPUT << " bytes";
            log(Level::WARNING, ss.str());
            return abort(502);
        }
        _output.append(buf, bytesRead);
        time(&_lastProgressTime);
        return RESPONSE_PENDING;
    }
    closeReadPipe();
    if (bytesRead < 0) {
        log(Level::WARNING, "read() from CGI pipe failed");
        return abort(502);
    }
    _outputDone = true;
    if (!_exited && _CGIPid > 0) {
        int status;
        if (waitpid(_CGIPid, &status, WNOHANG) == _CGIPid)
            recordExit(status);
    }
    if (!_exited)
        return RESPONSE_PENDING;  // superviseCGIs() reaps it and calls onExit()
    return finalize();
}

int CGI::onExit(int status) {
    recordExit(status);
    if (!_active || !_outputDone)
        return RESPONSE_PENDING;  // still draining stdout: buildResponse() finalizes on EOF
    return finalize();
}

int CGI::abort(int statusCode) {
    std::stringstream ss;
    ss << "CGI " << _request->getUri() << " aborted with " << statusCode;
    log(Level::WARNING, ss.str());
    killChild();
    closeReadPipe();
    closePostPipe();
    std::string().swap(_output);  // clear() would keep the memory (up to MAX_CGI_OUTPUT)
    _active = false;
    _request->setStatusCode(statusCode);
    _CGIResponse.setConnection(true);
    _CGIResponse.build(*_request);
    return RESPONSE_ERR;
}

// Server shutdown only: SIGKILL cannot be ignored, so the blocking waitpid() returns at once.
void CGI::terminate(void) {
    if (_CGIPid > 0) {
        kill(_CGIPid, SIGKILL);
        waitpid(_CGIPid, NULL, 0);
        _CGIPid = -1;
    }
    closeReadPipe();
    closePostPipe();
}

void CGI::killChild(void) {
    if (_CGIPid > 0 && !_exited)
        kill(_CGIPid, SIGKILL);
    _CGIPid = -1;  // forget it: superviseCGIs() still reaps the zombie
}

void CGI::recordExit(int status) {
    _exited = true;
    _exitStatus = status;
    _CGIPid = -1;  // reaped: the pid may be reused, never signal it again
}

int CGI::finalize(void) {
    bool cleanExit = WIFEXITED(_exitStatus) && WEXITSTATUS(_exitStatus) == 0;
    if (!cleanExit || _output.empty()) {
        std::stringstream ss;
        ss << "CGI " << _request->getUri() << " failed (";
        if (WIFSIGNALED(_exitStatus))
            ss << "killed by signal " << WTERMSIG(_exitStatus);
        else
            ss << "exit code " << WEXITSTATUS(_exitStatus);
        ss << ", " << _output.size() << " bytes of output)";
        log(Level::WARNING, ss.str());
        return abort(502);
    }
    _active = false;
    _CGIResponse.setConnection(true);
    if (!_setCookie.empty())
        _CGIResponse.addHeader(_setCookie);
    _CGIResponse.buildFromOutput(*_request, _output, _sessionId);
    return RESPONSE_READY;
}
