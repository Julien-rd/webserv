#include "CGIResponse.hpp"

#include "../Logger/Logger.hpp"
#include "../Session/SessionManager.hpp"
#include "../Utils/Macros.hpp"

#include <cctype>
#include <cstdlib>
#include <sstream>

CGIResponse::CGIResponse() {}

void CGIResponse::reset() { HttpResponse::reset(); }

void CGIResponse::build(HttpRequest &request) {
    _method = request.getMethod();
    _statusCode = request.getStatusCode() >= 400 ? request.getStatusCode() : 502;
    errorPage(request);
}

static std::string trim(const std::string &s) {
    size_t start = s.find_first_not_of(" \t");
    size_t end = s.find_last_not_of(" \t\r");
    return start == std::string::npos ? "" : s.substr(start, end - start + 1);
}

static std::string lower(std::string s) {
    for (size_t i = 0; i < s.size(); ++i)
        s[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(s[i])));
    return s;
}

// Status and Content-Length are handled here, X-Session-* are commands for the server-side
// session (never sent to the browser), everything else is forwarded unchanged.
bool CGIResponse::parseHeaders(const std::string &block, std::string &forwarded,
                               std::string &location, bool &hasCacheControl,
                               const std::string &sessionId) {
    std::istringstream lines(block);
    std::string        line;
    bool               hasStatus = false;

    while (std::getline(lines, line)) {
        if (!line.empty() && line[line.size() - 1] == '\r')
            line.erase(line.size() - 1);
        if (line.empty())
            continue;
        size_t colon = line.find(':');
        if (colon == std::string::npos || colon == 0)
            return false;
        std::string name = lower(line.substr(0, colon));
        std::string value = trim(line.substr(colon + 1));
        if (name == "status") {
            long code = std::strtol(value.c_str(), NULL, 10);
            if (code < 100 || code > 599)
                return false;
            _statusCode = code;
            hasStatus = true;
        } else if (name == "content-length") {
            continue;  // recomputed from the body we actually got
        } else if (name == "x-session-set" || name == "x-session-destroy") {
            Session *session = SessionManager::instance().find(sessionId);
            if (!session)
                continue;
            if (name == "x-session-destroy") {
                SessionManager::instance().destroy(sessionId);
                forwarded += SessionManager::expiredCookieHeader() + "\r\n";
            } else if (value.find('=') != std::string::npos)
                session->data[value.substr(0, value.find('='))] = value.substr(value.find('=') + 1);
        } else {
            if (name == "location")
                location = value;
            if (name == "cache-control")
                hasCacheControl = true;
            forwarded += line.substr(0, colon) + ": " + value + "\r\n";
        }
    }
    if (!hasStatus)
        _statusCode = location.empty() ? 200 : 302;  // RFC 3875 6.2.3/6.2.4
    return true;
}

void CGIResponse::buildFromOutput(HttpRequest &request, const std::string &output,
                                  const std::string &sessionId) {
    size_t sepLen = 4;
    size_t separator = output.find("\r\n\r\n");
    if (separator == std::string::npos || output.find("\n\n") < separator) {
        separator = output.find("\n\n");
        sepLen = 2;
    }
    std::string forwarded;
    std::string location;
    bool        hasCacheControl = false;
    _method = request.getMethod();
    if (separator == std::string::npos ||
        !parseHeaders(output.substr(0, separator), forwarded, location, hasCacheControl,
                      sessionId)) {
        log(Level::WARNING, "CGI output has no valid header section");
        _statusCode = 502;
        return errorPage(request);
    }
    _responseBody.assign(output.begin() + separator + sepLen, output.end());

    buildStatusLine();
    if (getTimeStamp() != 1)
        _response += "Date: " + _timeStamp + "\r\n";
    _response += "Server: " SERVER_SOFTWARE "\r\n";
    addConnectionHeader(request);
    if (!hasCacheControl)
        addCacheHeaders();
    _response += "X-Content-Type-Options: nosniff\r\n";
    _response += _extraHeaders;  // Set-Cookie of a new server-side session
    _response += forwarded;
    if (_statusCode != 204 && _statusCode != 304) {
        std::ostringstream length;
        length << _responseBody.size();
        _response += "Content-Length: " + length.str() + "\r\n";
    } else
        _responseBody.clear();
    _response += "\r\n";
}
