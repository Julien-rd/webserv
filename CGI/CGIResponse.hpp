#pragma once
#include "../Client/HttpResponse/HttpResponse.hpp"

// Turns what a CGI wrote to stdout ("Header: value" lines, empty line, body) into an
// HTTP response. The script's status (Status: header) and body are passed through,
// error statuses included; only a broken or empty output becomes a 502 error page.
class CGIResponse : public HttpResponse {
  public:
    CGIResponse();

    void reset();
    void build(HttpRequest &request);  // error page with the status set on the request
    void buildFromOutput(HttpRequest &request, const std::string &output,
                         const std::string &sessionId);

  private:
    bool parseHeaders(const std::string &block, std::string &forwarded, std::string &location,
                      bool &hasCacheControl, const std::string &sessionId);
};
