#include "../Utils/Macros.hpp"
#include "CGI.hpp"

#include <cctype>
#include <sstream>

// CGI/1.1 meta-variables (RFC 3875 section 4.1) plus every request header as HTTP_*.
// extraEnv comes from the Client: SERVER_NAME, SERVER_PORT, REMOTE_ADDR, SESSION_*.
void CGI::buildEnv(const UriResult &route, const std::vector<std::string> &extraEnv) {
    const HttpRequest &request = *_request;
    const t_location  &location = *request.getLocation();
    std::ostringstream length;
    length << request.getBody().size();

    _env.clear();
    _env.push_back("GATEWAY_INTERFACE=CGI/1.1");
    _env.push_back("SERVER_SOFTWARE=" SERVER_SOFTWARE);
    _env.push_back("SERVER_PROTOCOL=" + request.getHttpVersion());
    _env.push_back("REQUEST_METHOD=" + request.getMethod());
    _env.push_back("REQUEST_URI=" + request.getRawUri());
    _env.push_back("SCRIPT_NAME=" + route.scriptName);
    // The child runs in the script's directory, so the plain file name is the right path.
    // php-cgi needs SCRIPT_FILENAME and REDIRECT_STATUS (cgi.force_redirect).
    _env.push_back("SCRIPT_FILENAME=" + _scriptFile);
    _env.push_back("REDIRECT_STATUS=200");
    // PATH_INFO is the path after the script name (/cgi-bin/env.py/extra -> /extra). Without
    // one it is the script's own path, as the subject asks ("full path as PATH_INFO"): the 42
    // cgi_tester refuses an empty PATH_INFO.
    _env.push_back("PATH_INFO=" + (route.pathInfo.empty() ? route.scriptName : route.pathInfo));
    _env.push_back("QUERY_STRING=" + request.getQuery());
    _env.push_back("DOCUMENT_ROOT=" + (location.alias.empty() ? location.root : location.alias));
    if (!request.getBody().empty() || request.getMethod() == "POST")
        _env.push_back("CONTENT_LENGTH=" + length.str());  // body is already un-chunked
    if (!request.getHeader("content-type").empty())
        _env.push_back("CONTENT_TYPE=" + request.getHeader("content-type"));

    const std::map<std::string, std::string> &headers = request.getHeaders();
    for (std::map<std::string, std::string>::const_iterator it = headers.begin();
         it != headers.end();
         ++it) {
        if (it->first == "content-length" || it->first == "content-type" || it->first == "proxy")
            continue;  // already above / "httpoxy" (CVE-2016-5385)
        std::string name = "HTTP_";
        for (size_t i = 0; i < it->first.size(); ++i)
            name += it->first[i] == '-' ? '_' : static_cast<char>(toupper(it->first[i]));
        _env.push_back(name + "=" + it->second);
    }
    _env.insert(_env.end(), extraEnv.begin(), extraEnv.end());
}
