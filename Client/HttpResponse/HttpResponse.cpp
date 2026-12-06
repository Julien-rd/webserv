#include "HttpResponse.hpp"

#include "../../ConfigParser/Parser.hpp"
#include "../../Logger/Logger.hpp"
#include "../../Utils/Macros.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

const std::string HttpResponse::_httpVersion = "HTTP/1.1";

HttpResponse::HttpResponse() : _statusCode(0), _responseClass(0), _keepAlive(true) {
    _mimeTypes["html"] = "text/html";
    _mimeTypes["htm"] = "text/html";
    _mimeTypes["css"] = "text/css";
    _mimeTypes["js"] = "application/javascript";
    _mimeTypes["json"] = "application/json";
    _mimeTypes["xml"] = "application/xml";
    _mimeTypes["txt"] = "text/plain";
    _mimeTypes["md"] = "text/markdown";
    _mimeTypes["csv"] = "text/csv";
    _mimeTypes["png"] = "image/png";
    _mimeTypes["jpg"] = "image/jpeg";
    _mimeTypes["jpeg"] = "image/jpeg";
    _mimeTypes["gif"] = "image/gif";
    _mimeTypes["webp"] = "image/webp";
    _mimeTypes["svg"] = "image/svg+xml";
    _mimeTypes["ico"] = "image/x-icon";
    _mimeTypes["pdf"] = "application/pdf";
    _mimeTypes["zip"] = "application/zip";
    _mimeTypes["mp3"] = "audio/mpeg";
    _mimeTypes["mp4"] = "video/mp4";
    _mimeTypes["woff"] = "font/woff";
    _mimeTypes["woff2"] = "font/woff2";
}

HttpResponse::~HttpResponse() {}

void HttpResponse::reset() {
    _timeStamp.clear();
    _reasonPhrase.clear();
    _response.clear();
    _responseBody.clear();
    _statusCodeStr.clear();
    _method.clear();
    _extraHeaders.clear();
    _statusCode = 0;
    _responseClass = 0;
    _keepAlive = true;
}

bool HttpResponse::keepConnection() const { return _keepAlive; }
void HttpResponse::setConnection(bool keepAlive) { _keepAlive = keepAlive; }
int  HttpResponse::getStatusCode() const { return static_cast<int>(_statusCode); }
void HttpResponse::addHeader(const std::string &line) { _extraHeaders += line + "\r\n"; }

std::vector<char> HttpResponse::getFullResponse() const {
    std::vector<char> fullResponse(_response.begin(), _response.end());
    fullResponse.insert(fullResponse.end(), _responseBody.begin(), _responseBody.end());
    return fullResponse;
}

/* ================================ routing ================================ */

// root: the whole URI is appended (root www; /img/a.png -> www/img/a.png)
// alias: the location prefix is replaced (location /img/ { alias pics; } -> pics/a.png)
std::string mapToFilesystem(const t_location &location, const std::string &uriPath) {
    std::string base = location.alias.empty() ? location.root : location.alias;
    std::string rest = location.alias.empty() ? uriPath : uriPath.substr(location.name.size());
    if (rest.empty() || rest[0] != '/')
        rest = "/" + rest;
    if (!base.empty() && base[base.size() - 1] == '/')
        base.erase(base.size() - 1);
    return base + rest;
}

UriResult HttpResponse::result(int code, e_action action, const std::string &path) {
    UriResult result;
    result.httpCode = code;
    result.action = action;
    result.path = path;
    return result;
}

static bool isRegularFile(const std::string &path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

// Finds a path segment whose extension has a cgi_config in this location:
// "/cgi-bin/env.py/extra" -> script "/cgi-bin/env.py", PATH_INFO "/extra".
// Returns true when the request is for a CGI (or for a missing script: 404).
bool HttpResponse::findCgiScript(const HttpRequest &request, const std::string &uriPath,
                                 UriResult &out) const {
    const t_location &location = *request.getLocation();
    if (location.cgi.empty())
        return false;
    size_t start = 0;
    while (start < uriPath.size()) {
        size_t      end = uriPath.find('/', start + 1);
        std::string segment = uriPath.substr(
            start + 1, end == std::string::npos ? std::string::npos : end - start - 1);
        size_t dot = segment.rfind('.');
        std::map<std::string, std::string>::const_iterator cgi = location.cgi.end();
        if (dot != std::string::npos && dot > 0)
            cgi = location.cgi.find(segment.substr(dot));
        if (cgi != location.cgi.end()) {
            std::string script = uriPath.substr(0, end);
            std::string path = mapToFilesystem(location, script);
            struct stat st;
            if (stat(path.c_str(), &st) == -1) {
                out = result(404, ACTION_ERROR, "");
                return true;
            }
            if (S_ISREG(st.st_mode)) {
                if (access(path.c_str(), R_OK) != 0) {
                    out = result(403, ACTION_ERROR, "");
                    return true;
                }
                out = result(200, ACTION_CGI, path);
                out.interpreter = cgi->second;
                out.scriptName = script;
                out.pathInfo = end == std::string::npos ? "" : uriPath.substr(end);
                return true;
            }  // a directory named like a script: keep looking
        }
        if (end == std::string::npos)
            break;
        start = end;
    }
    return false;
}

/**
 * @brief Decides what to do with a fully parsed request, in this order:
 *        return directive -> allowed method -> CGI script -> upload (POST) ->
 *        missing file -> DELETE -> directory (redirect to "/", index, autoindex) -> file.
 */
UriResult HttpResponse::route(const HttpRequest &request) {
    const t_location  &location = *request.getLocation();
    const std::string &method = request.getMethod();
    const std::string &uri = request.getUri();

    if (location.redirect.first != 0) {
        if (location.redirect.second.empty())  // return 403;
            return result(location.redirect.first, ACTION_ERROR, "");
        return result(location.redirect.first, ACTION_REDIRECT, location.redirect.second);
    }
    if (!isMethodAllowed(location, method))
        return result(405, ACTION_ERROR, "");

    UriResult cgi;
    if (findCgiScript(request, uri, cgi))
        return cgi;

    std::string path = mapToFilesystem(location, uri);
    if (method == "POST") {
        if (location.uploadStore.empty())  // nothing here can take a request body
            return result(405, ACTION_ERROR, "");
        return result(201, ACTION_UPLOAD, path);
    }
    struct stat st;
    if (stat(path.c_str(), &st) == -1)
        return result(404, ACTION_ERROR, "");
    if (method == "DELETE")
        return result(204, ACTION_DELETE, path);
    if (S_ISDIR(st.st_mode)) {
        if (uri[uri.size() - 1] != '/') {
            std::string target = percentEncodePath(uri) + "/";
            if (!request.getQuery().empty())
                target += "?" + request.getQuery();
            return result(301, ACTION_REDIRECT, target);
        }
        for (size_t i = 0; i < location.index.size(); ++i) {
            std::string candidate = path + location.index[i];
            if (!isRegularFile(candidate))
                continue;
            if (findCgiScript(request, uri + location.index[i], cgi))  // e.g. index index.py;
                return cgi;
            if (access(candidate.c_str(), R_OK) != 0)
                return result(403, ACTION_ERROR, "");
            return result(200, ACTION_FILE, candidate);
        }
        if (location.autoindex == 1)
            return result(200, ACTION_AUTOINDEX, path);
        return result(403, ACTION_ERROR, "");  // directory without index, listing disabled
    }
    if (!S_ISREG(st.st_mode) || access(path.c_str(), R_OK) != 0)
        return result(403, ACTION_ERROR, "");
    return result(200, ACTION_FILE, path);
}

/* ================================ building ================================ */

void HttpResponse::build(HttpRequest &request) {
    _method = request.getMethod();
    if (request.getStatusCode() >= 400 || request.getLocation() == NULL) {
        _statusCode = request.getStatusCode() >= 400 ? request.getStatusCode() : 400;
        return errorPage(request);
    }
    respond(request, route(request));
}

void HttpResponse::respond(HttpRequest &request, const UriResult &result) {
    std::vector<std::string> saved;
    std::string              contentType = "text/html";

    _method = request.getMethod();
    _statusCode = result.httpCode;
    switch (result.action) {
    case ACTION_ERROR:
    case ACTION_CGI:  // started by Client, never built here
        return errorPage(request);
    case ACTION_DELETE:
        _statusCode = deleteFile(result.path);
        if (_statusCode != 204)
            return errorPage(request);
        break;
    case ACTION_UPLOAD:
        _statusCode = upload(request, saved);
        if (_statusCode >= 400)
            return errorPage(request);
        uploadBody(request, saved);
        break;
    case ACTION_FILE: {
        if (!fileBody(result.path))
            return errorPage(request);
        size_t dot = result.path.rfind('.');
        contentType = "application/octet-stream";
        if (dot != std::string::npos && result.path.find('/', dot) == std::string::npos) {
            std::string ext = result.path.substr(dot + 1);
            for (size_t i = 0; i < ext.size(); ++i)
                ext[i] = static_cast<char>(tolower(static_cast<unsigned char>(ext[i])));
            std::map<std::string, std::string>::const_iterator it = _mimeTypes.find(ext);
            if (it != _mimeTypes.end())
                contentType = it->second;
        }
        break;
    }
    case ACTION_AUTOINDEX:
        autoindexBody(result.path, request.getUri());
        if (_statusCode >= 400)
            return errorPage(request);
        break;
    case ACTION_REDIRECT: {
        std::string html = "<!DOCTYPE html>\n<html><body><p>Moved to <a href=\"" +
                           escapeHtml(result.path) + "\">" + escapeHtml(result.path) +
                           "</a></p></body></html>\n";
        _responseBody.assign(html.begin(), html.end());
        break;
    }
    }
    buildStatusLine();
    addHeaders(request);
    if (result.action == ACTION_REDIRECT)
        _response += "Location: " + result.path + "\r\n";
    addContentHeaders(contentType);
    _response += "\r\n";
}

void HttpResponse::addContentHeaders(const std::string &contentType) {
    if (_statusCode == 204) {  // no body, no Content-Length (RFC 9110 8.6)
        _responseBody.clear();
        return;
    }
    std::ostringstream ss;
    ss << _responseBody.size();
    _response += "Content-Type: " + contentType + "\r\n";
    _response += "Content-Length: " + ss.str() + "\r\n";
}

// Regular files are read here directly: epoll cannot watch them (epoll_ctl() returns EPERM)
// and they are always "ready" for poll/select anyway.
bool HttpResponse::fileBody(const std::string &path) {
    struct stat st;
    if (stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
        _statusCode = 404;
        return false;
    }
    int fd = open(path.c_str(), O_RDONLY);
    if (fd < 0) {
        _statusCode = 403;
        return false;
    }
    _responseBody.resize(st.st_size);
    size_t total = 0;
    while (total < static_cast<size_t>(st.st_size)) {
        ssize_t bytesRead = read(fd, &_responseBody[total], st.st_size - total);
        if (bytesRead < 0) {
            close(fd);
            _statusCode = 500;
            return false;
        }
        if (bytesRead == 0)  // file shrank while reading
            break;
        total += bytesRead;
    }
    close(fd);
    _responseBody.resize(total);
    return true;
}

int HttpResponse::deleteFile(const std::string &path) {
    struct stat st;
    if (stat(path.c_str(), &st) == -1)
        return 404;
    if (!S_ISREG(st.st_mode))
        return 403;  // directories are never deleted
    std::string dir = path.substr(0, path.rfind('/') + 1);
    if (access(dir.empty() ? "." : dir.c_str(), W_OK) != 0)
        return 403;
    if (std::remove(path.c_str()) != 0)
        return 500;
    log(Level::INFO, "deleted " + path);
    return 204;
}

/* ================================ helpers ================================ */

std::string escapeHtml(const std::string &str) {
    std::string result;
    for (std::string::const_iterator it = str.begin(); it != str.end(); ++it) {
        switch (*it) {
        case '&':
            result += "&amp;";
            break;
        case '<':
            result += "&lt;";
            break;
        case '>':
            result += "&gt;";
            break;
        case '"':
            result += "&quot;";
            break;
        case '\'':
            result += "&#39;";
            break;
        default:
            result += *it;
        }
    }
    return result;
}

// Percent-encodes everything but unreserved characters and '/' (for Location and links).
std::string percentEncodePath(const std::string &str) {
    static const char hex[] = "0123456789ABCDEF";
    std::string       out;
    for (size_t i = 0; i < str.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(str[i]);
        if (isalnum(c) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~')
            out += static_cast<char>(c);
        else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

void HttpResponse::autoindexBody(const std::string &dirPath, const std::string &uri) {
    DIR *dir = opendir(dirPath.c_str());
    if (!dir) {
        _statusCode = 403;
        return;
    }
    std::vector<std::string> names;
    for (struct dirent *entry = readdir(dir); entry; entry = readdir(dir))
        if (std::string(entry->d_name) != ".")
            names.push_back(entry->d_name);
    closedir(dir);
    std::sort(names.begin(), names.end());

    std::ostringstream html;
    html << "<!DOCTYPE html>\n<html>\n<head><meta charset=\"utf-8\"><title>Index of "
         << escapeHtml(uri) << "</title></head>\n<body>\n<h1>Index of " << escapeHtml(uri)
         << "</h1>\n<hr>\n<pre>\n";
    for (size_t i = 0; i < names.size(); ++i) {
        struct stat st;
        bool        found = stat((dirPath + names[i]).c_str(), &st) == 0;
        bool        isDir = found && S_ISDIR(st.st_mode);
        std::string label = names[i] + (isDir ? "/" : "");
        html << "<a href=\"" << percentEncodePath(names[i]) << (isDir ? "/" : "") << "\">"
             << escapeHtml(label) << "</a>";
        if (found && !isDir && label.size() < 50)
            html << std::string(50 - label.size(), ' ') << st.st_size << " bytes";
        html << "\n";
    }
    html << "</pre>\n<hr>\n</body>\n</html>\n";
    std::string body = html.str();
    _responseBody.assign(body.begin(), body.end());
}

/* ================================ headers ================================ */

int HttpResponse::getTimeStamp() {
    char   buf[64];
    time_t now = time(0);
    if (now == (time_t) -1)
        return 1;
    struct tm *timeinfo = gmtime(&now);
    if (timeinfo == NULL)
        return 1;
    strftime(buf, sizeof buf, "%a, %d %b %Y %H:%M:%S GMT", timeinfo);
    _timeStamp = buf;
    return 0;
}

void HttpResponse::buildStatusLine() {
    std::ostringstream st;
    st << _statusCode;
    _statusCodeStr = st.str();
    _responseClass = _statusCode / 100;
    getReasonPhrase();
    _response = _httpVersion + " " + _statusCodeStr + " " + _reasonPhrase + "\r\n";
}

// Pages change while you test (uploads, deletes, config edits): make browsers revalidate
// instead of caching for an hour, and never store error pages.
void HttpResponse::addCacheHeaders() {
    if (_responseClass == SUCCESS || _responseClass == REDIR)
        _response += "Cache-Control: no-cache\r\n";
    else
        _response += "Cache-Control: no-store\r\n";
}

void HttpResponse::addSecurityHeaders() {
    _response += "Referrer-Policy: strict-origin-when-cross-origin\r\n";
    _response += "X-Content-Type-Options: nosniff\r\n";
    _response += "X-Frame-Options: DENY\r\n";
    _response += "Content-Security-Policy: default-src 'self'; style-src 'self' 'unsafe-inline'; "
                 "form-action 'self'; img-src 'self' data:;\r\n";
}

void HttpResponse::addConnectionHeader(const HttpRequest &request) {
    std::string connection = request.getHeader("connection");
    for (size_t i = 0; i < connection.size(); ++i)
        connection[i] = static_cast<char>(tolower(static_cast<unsigned char>(connection[i])));

    if (_keepAlive == false) {
        _response += "Connection: close\r\n";
        return;
    }
    // After these errors the rest of the stream cannot be trusted: close.
    if (_statusCode == 400 || _statusCode == 408 || _statusCode == 413 || _statusCode == 414 ||
        _statusCode == 417 || _statusCode == 431 || _statusCode == 501 || _statusCode == 505)
        _keepAlive = false;
    else if (request.getHttpVersion() == "HTTP/1.0")
        _keepAlive = connection == "keep-alive";
    else
        _keepAlive = connection != "close";
    _response += _keepAlive ? "Connection: keep-alive\r\n" : "Connection: close\r\n";
}

void HttpResponse::addHeaders(const HttpRequest &request) {
    if (getTimeStamp() != 1)
        _response += "Date: " + _timeStamp + "\r\n";
    _response += "Server: " SERVER_SOFTWARE "\r\n";
    addConnectionHeader(request);
    addCacheHeaders();
    addSecurityHeaders();
    _response += _extraHeaders;
}

// Error response: the server's error_page for this code if there is one, else a default.
void HttpResponse::errorPage(const HttpRequest &request) {
    if (_statusCode < 400)
        _statusCode = 500;
    _responseBody.clear();
    buildStatusLine();
    addHeaders(request);
    if (_statusCode == 405)
        _response += "Allow: " + allowedMethodsList(request.getLocation()) + "\r\n";

    std::string     html;
    const t_server *server = request.getServer();
    if (server) {
        std::map<int, std::string>::const_iterator page = server->errorPages.find(_statusCode);
        if (page != server->errorPages.end()) {
            std::ifstream file(page->second.c_str(), std::ios::in | std::ios::binary);
            if (file.is_open()) {
                std::ostringstream buf;
                buf << file.rdbuf();
                html = buf.str();
            } else
                log(Level::WARNING, "error_page " + page->second + " cannot be opened");
        }
    }
    if (html.empty())
        html = "<!DOCTYPE html>\n<html>\n<head><title>" + _statusCodeStr + " " + _reasonPhrase +
               "</title></head>\n<body>\n<h1>" + _statusCodeStr + " " + _reasonPhrase +
               "</h1>\n<hr><p>" SERVER_SOFTWARE "</p>\n</body>\n</html>\n";
    _responseBody.assign(html.begin(), html.end());
    addContentHeaders("text/html");
    _response += "\r\n";
}
