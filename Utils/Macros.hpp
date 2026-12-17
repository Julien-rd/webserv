#pragma once

#include <cstddef>

#define BUFFER_SIZE 4096

#define DEFAULT_CGI_TIMEOUT 10       // s without CGI progress (stdin written / stdout read) -> 504
#define LINGER_TIMEOUT 2             // s to drain a client after an error response before closing
#define DEFAULT_MAX_BODY 1048576     // client_max_body_size when the config sets none (1M)
#define MAX_BODY_LIMIT 1073741824UL  // largest client_max_body_size (1G); 0 in the config means this
#define MAX_BACKLOG 4194304          // unparsed bytes buffered while a response/CGI is pending
#define MAX_CGI_OUTPUT 134217728UL   // CGI output buffered at most (128M); more: 502

#define SERVER_SOFTWARE "webserv/1.0"

const size_t MAX_METHOD_LEN = 8;
const size_t MAX_URI_LEN = 8192;
const size_t MAX_HTTP_LEN = 8;
const size_t MAX_FIELD_LEN = 8192;
const size_t MAX_HEADERS = 100;
const size_t MAX_HEADER_SUM = 32768;
const size_t MAX_CHUNK_LINE = 64;
const size_t MAX_TRAILER_SUM = 8192;

enum e_closeReason {
    CLOSE_CLEAN,         // normal keep-alive end, client done, no error to report
    CLOSE_CLIENT_ERROR,  // bad request, etc. -> send error page first
    CLOSE_SERVER_ERROR   // 500-type situation -> send error page first
};
