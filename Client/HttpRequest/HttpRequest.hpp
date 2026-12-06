#pragma once
#include "../../ConfigParser/Structs.hpp"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

enum state { METHOD, URI, HTTP_VERSION, CR, FIELD_NAME, FIELD_VALUE, EOH, BODY, BODY_CHUNKED };

enum chunkedBodyState { BYTES, LINE, _EOF };

typedef struct s_uri {
    std::string raw;    //  "/cgi-bin/env.py/extra?key=value" exactly as received
    std::string path;   //  "/cgi-bin/env.py/extra" percent-decoded, "//" merged
    std::string query;  //  "key=value" (still encoded, as CGI expects it)
} t_uri;

// enum method{
//     GET,
//     HEAD, apparently: The methods GET and HEAD MUST be supported by all
//     general-purpose servers POST, DELETE,
// }; maybe better performance

class HttpRequest {

  public:
    HttpRequest(const HttpRequest &obj);
    HttpRequest();
    const HttpRequest &operator=(const HttpRequest &obj);

    int  parseHttpRequest(std::string &recvBuffer, size_t bytes_read);
    int  parseURIContent(void);
    bool parsingDone();
  
    void init(const t_listenGroup *group);
    void reset();
    bool isEmpty() const;        // nothing of a request received yet
    bool takeContinue();         // true once if "Expect: 100-continue" should be answered

    // getters
    int                                       getStatusCode() const;
    size_t                                    getBytesRead() const;
    const std::vector<char>                  &getBody() const;
    const std::string                        &getMethod() const;
    const std::string                        &getUri() const;
    const std::map<std::string, std::string> &getHeaders() const;
    state                                     getCurrentState() const;
    size_t                                    getContentLength() const;
    const t_uri                              &getUriData() const;
    const std::string                        &getBuffer() const;
    chunkedBodyState                          getChunkedBodyState() const;
    size_t                                    getBytesNeeded() const;
    std::string                               getHttpVersion() const;
    std::string                               getQuery() const;
    const std::string                        &getRawUri() const;
    std::string                               getHeader(const std::string &lowerName) const;
    const t_server                           *getServer() const;    // never NULL after init()
    const t_location                         *getLocation() const;  // NULL until headers are parsed

    // setters
    void setStatusCode(int status);

  private:
    std::string                        _method;
    std::string                        _uri;
    std::map<std::string, std::string> _headers;
    state                              _currentState;
    size_t                             _contentLength;
    t_uri                              _uriData;
    std::string                        _buffer;
    chunkedBodyState                   _chunkedBodyState;
    size_t                             _bytesNeeded;
    std::string                        _httpVersion;
    std::string                        _fieldName;
    std::string                        _fieldValue;
    size_t                             _bytesRead;  // FIX: this this needs a better name workflow
    int                                _statusCode;
    bool                               _parsingDone;
    std::vector<char>                  _body;
    size_t                             _clientMaxBody;
    size_t                             _headerBytes;
    const t_listenGroup               *_group;
    const t_server                    *_server;
    const t_location                  *_location;
    bool                               _expectContinue;

    // size_t _bytes_read implent bytes_read!!! erase is to inefficient

    bool validateURIPath(std::string &path);
    bool validMethod();
    bool validUri();
    bool validHttpsVersion();
    bool hasHostHeader();
    bool hasContentLength();
    bool isChunked();
    bool validNewLine(std::string &recvBuffer);
    bool containsWhiteSpaces();
    int  parseHeaders(std::string &recvBuffer);
    int  parseRequestLine(std::string &recvBuffer);
    int  bodyMode(const std::string &recvBuffer);
    void parseBody(const std::string &recvBuffer);
    int  parseChunkedBody(const std::string &recvBuffer);
    bool saveData();
    bool validateMandatoryHeaders();
    void trim();
    void findSeperator(std::string &recvBuffer, char seperator, size_t &pos, size_t &max_pos);
    bool extractContent(std::string &recvBuffer, size_t pos);
    bool brokenSyntax(size_t pos, size_t max_pos);
    bool addHeader();
    bool isTooLong(size_t pending);
    bool resolveTarget();
    void skipLeadingNewlines(const std::string &recvBuffer);
};
