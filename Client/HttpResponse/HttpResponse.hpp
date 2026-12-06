#pragma once
#include "../../ConfigParser/Structs.hpp"
#include "../HttpRequest/HttpRequest.hpp"

#include <map>
#include <string>
#include <vector>

// What route() decided to do with a request.
enum e_action {
    ACTION_ERROR,      // answer with httpCode (error page)
    ACTION_REDIRECT,   // answer with httpCode and Location: path
    ACTION_FILE,       // send the file at path
    ACTION_AUTOINDEX,  // list the directory at path
    ACTION_DELETE,     // delete the file at path
    ACTION_UPLOAD,     // save the request body into the location's upload_store
    ACTION_CGI         // run path with interpreter (Client starts the CGI)
};

struct UriResult {
    int         httpCode;
    e_action    action;
    std::string path;         // filesystem path, or the redirect target
    std::string interpreter;  // ACTION_CGI: e.g. /usr/bin/python3
    std::string scriptName;   // ACTION_CGI: URI of the script, e.g. /cgi-bin/env.py
    std::string pathInfo;     // ACTION_CGI: URI part after the script, e.g. /extra/path
};

enum responseClass { INFO = 1, SUCCESS = 2, REDIR = 3, CLIENT_ERR = 4, SERVER_ERR = 5 };

class HttpResponse {
  public:
    HttpResponse();
    virtual ~HttpResponse();

    UriResult    route(const HttpRequest &request);
    void         respond(HttpRequest &request, const UriResult &result);
    virtual void build(HttpRequest &request);  // routes and responds, or error page if the
                                               // request already carries a status >= 400
    void         addHeader(const std::string &line);  // e.g. Set-Cookie; kept until reset()

    std::vector<char> getFullResponse() const;
    virtual void      reset();
    void              setConnection(bool keepAlive);
    bool              keepConnection() const;
    int               getStatusCode() const;

  protected:
    std::map<std::string, std::string> _mimeTypes;
    std::string                        _timeStamp;
    std::string                        _reasonPhrase;
    static const std::string           _httpVersion;
    size_t                             _statusCode;
    size_t                             _responseClass;
    std::string                        _response;      // status line + headers
    std::vector<char>                  _responseBody;
    std::string                        _method;
    std::string                        _statusCodeStr;
    std::string                        _extraHeaders;  // from addHeader()
    bool                               _keepAlive;

    void buildStatusLine();
    void errorPage(const HttpRequest &request);
    void getReasonPhrase();
    int  getTimeStamp();

    virtual void addHeaders(const HttpRequest &request);
    void         addCacheHeaders();
    void         addSecurityHeaders();
    void         addConnectionHeader(const HttpRequest &request);
    void         addContentHeaders(const std::string &contentType);

    // routing helpers
    static UriResult result(int code, e_action action, const std::string &path);
    bool             findCgiScript(const HttpRequest &request, const std::string &uriPath,
                                   UriResult &out) const;
    bool             fileBody(const std::string &path);
    void             autoindexBody(const std::string &dirPath, const std::string &uri);
    int              deleteFile(const std::string &path);
    int              upload(const HttpRequest &request, std::vector<std::string> &savedNames);
    void             uploadBody(const HttpRequest &request, const std::vector<std::string> &names);

    // Http Phrase getters
    void getReasonPhraseInfo();
    void getReasonPhraseSuccess();
    void getReasonPhraseRedir();
    void getReasonPhraseClientErr();
    void getReasonPhraseServerErr();
};

std::string escapeHtml(const std::string &str);
std::string percentEncodePath(const std::string &str);
std::string mapToFilesystem(const t_location &location, const std::string &uriPath);
