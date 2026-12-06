#pragma once

#include "../Logger/Logger.hpp"

#include <cstddef>
#include <map>
#include <string>
#include <vector>

/* ---------- parse tree (Tokenizer -> ParseTree -> EvalTree) ---------- */

struct Node {
    int                      tag, type;
    size_t                   line;  // line of the config file the statement starts on
    std::vector<Node *>      content;
    std::vector<std::string> args;
};

enum types { CONTEXT, DIRECTIVE, BASE };

enum d_tags {
    ERRORPAGE,
    LOGLVL,
    INDEX,
    TRYFILES,
    CLIENT_MAX_BODY_SIZE,
    ROOT,
    ALIAS,
    LISTEN,
    AUTOINDEX,
    RETURN,
    ALLOWMETHODS,
    MAX_CLIENTS,
    CGI_CONFIG,
    CLIENT_TIMEOUT,
    CGI_TIMEOUT_DIRECTIVE,
    SERVER_NAME,
    UPLOAD_STORE,
    SESSION
};

enum c_tags { SERVER, LOCATION, MAIN };

/* ---------- evaluated configuration ---------- */

static const size_t UNSET_SIZE = static_cast<size_t>(-1);

typedef struct s_listen {
    std::string ip;    // dotted IPv4, "0.0.0.0" = every interface
    std::string port;  // "1".."65535"
} t_listen;

// A location block. Directives written directly in a server block are stored in
// t_server::defaults (same struct) and copied into every location that does not set
// them itself (see finalizeServer() in EvalTree.cpp).
typedef struct s_location {
    std::string                        name;           // URI prefix, e.g. "/images/"
    std::string                        root;           // directory the whole URI is appended to
    std::string                        alias;          // directory that replaces the prefix
    std::vector<std::string>           index;          // files tried for a directory request
    int                                autoindex;      // -1 = not set, 0 = off, 1 = on
    std::pair<int, std::string>        redirect;       // return: code (0 = none) and URL
    std::vector<std::string>           allowMethods;   // GET / POST / DELETE
    std::map<std::string, std::string> cgi;            // ".py" -> "/usr/bin/python3"
    std::string                        uploadStore;    // directory POSTed files are saved in
    size_t                             clientMaxBody;  // bytes, UNSET_SIZE = not set
    int                                session;        // -1 = not set, 0 = off, 1 = on
} t_location;

typedef struct s_server {
    size_t                     line;  // where the server block starts (for messages)
    std::vector<t_listen>      listens;
    std::vector<std::string>   serverNames;  // lowercase
    std::map<int, std::string> errorPages;   // status code -> file
    t_location                 defaults;     // server-level location directives
    std::vector<t_location>    locations;    // always contains a "/" location after parsing
} t_server;

// One listening socket. Every server block listening on that ip:port is a virtual host
// on it; servers[0] (the first one in the file) answers requests whose Host header
// matches no server_name.
typedef struct s_listenGroup {
    t_listen                      address;
    std::vector<const t_server *> servers;
} t_listenGroup;

typedef struct s_config {
    bool                       serverFlag, locationFlag;  // parser state
    unsigned int               maxClients;
    unsigned int               clientTimeout;  // seconds
    unsigned int               cgiTimeout;     // seconds
    Level::Value               logLvl;
    std::vector<t_server>      servers;
    std::vector<t_listenGroup> listenGroups;  // built from servers once parsing is done
} t_config;
