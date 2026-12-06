#include "../Utils/Macros.hpp"
#include "Parser.hpp"
#include "Structs.hpp"

#include <sstream>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

// Walks the parse tree and fills t_config. Errors are thrown as ConfigError with the line
// of the offending statement, so the message can be printed as is.

class ConfigError : public std::runtime_error {
  public:
    explicit ConfigError(const std::string &msg) : std::runtime_error(msg) {}
};

static std::string atLine(size_t line) {
    std::ostringstream ss;
    ss << "line " << line << ": ";
    return ss.str();
}

static t_location newLocation(const std::string &name) {
    t_location location;
    location.name = name;
    location.autoindex = -1;
    location.redirect = std::make_pair(0, std::string());
    location.clientMaxBody = UNSET_SIZE;
    location.session = -1;
    return location;
}

/* ---------------- directives ---------------- */

static void globalDirective(const Node *node, t_config &config) {
    switch (node->tag) {
    case LOGLVL:
        return parseLogLvl(node->args, config.logLvl);
    case MAX_CLIENTS:
        return parseNumber(node->args, config.maxClients, 1, 100000);
    case CLIENT_TIMEOUT:
        return parseNumber(node->args, config.clientTimeout, 1, 3600);
    case CGI_TIMEOUT_DIRECTIVE:
        return parseNumber(node->args, config.cgiTimeout, 1, 3600);
    default:
        throw std::runtime_error("this directive belongs inside a server block");
    }
}

// Directives that may appear in a server block (as defaults) and in a location block.
static bool locationDirective(const Node *node, t_location &location, bool inLocation) {
    switch (node->tag) {
    case ROOT:
        parseRoot(node->args, location);
        return true;
    case ALIAS:
        if (!inLocation)
            throw std::runtime_error("alias is only allowed inside a location block");
        parseAlias(node->args, location);
        return true;
    case INDEX:
    case TRYFILES:
        parseIndex(node->args, location);
        return true;
    case AUTOINDEX:
        parseAutoindex(node->args, location);
        return true;
    case RETURN:
        parseReturn(node->args, location);
        return true;
    case ALLOWMETHODS:
        parseAllowMethods(node->args, location);
        return true;
    case CGI_CONFIG:
        parseCGIConfig(node->args, location);
        return true;
    case UPLOAD_STORE:
        parseUploadStore(node->args, location);
        return true;
    case CLIENT_MAX_BODY_SIZE:
        parseMaxBody(node->args, location);
        return true;
    case SESSION:
        parseSession(node->args, location);
        return true;
    default:
        return false;
    }
}

static void serverDirective(const Node *node, t_server &server) {
    switch (node->tag) {
    case LISTEN:
        return parseListen(node->args, server);
    case SERVER_NAME:
        return parseServerName(node->args, server);
    case ERRORPAGE:
        return parseErrorPages(node->args, server);
    default:
        throw std::runtime_error("this directive belongs outside of the server blocks");
    }
}

static void evalDirective(const Node *node, t_config &config) {
    if (!config.serverFlag)
        return globalDirective(node, config);
    t_server &server = config.servers.back();
    if (config.locationFlag) {
        if (!locationDirective(node, server.locations.back(), true))
            throw std::runtime_error("this directive is not allowed inside a location block");
        return;
    }
    if (!locationDirective(node, server.defaults, false))
        serverDirective(node, server);
}

/* ---------------- end of a server block: defaults and inheritance ---------------- */

static void inherit(t_location &location, const t_location &defaults) {
    if (location.root.empty() && location.alias.empty())
        location.root = defaults.root;
    if (location.index.empty())
        location.index = defaults.index;
    if (location.autoindex == -1)
        location.autoindex = defaults.autoindex;
    if (location.redirect.first == 0)
        location.redirect = defaults.redirect;
    if (location.allowMethods.empty())
        location.allowMethods = defaults.allowMethods;
    location.cgi.insert(defaults.cgi.begin(), defaults.cgi.end());  // keeps own entries
    if (location.uploadStore.empty())
        location.uploadStore = defaults.uploadStore;
    if (location.clientMaxBody == UNSET_SIZE)
        location.clientMaxBody = defaults.clientMaxBody;
    if (location.session == -1)
        location.session = defaults.session;
}

static void finalizeServer(t_server &server) {
    t_location &defaults = server.defaults;
    if (defaults.index.empty())
        defaults.index.push_back("index.html");
    if (defaults.autoindex == -1)
        defaults.autoindex = 0;
    if (defaults.allowMethods.empty()) {
        defaults.allowMethods.push_back("GET");
        defaults.allowMethods.push_back("POST");
        defaults.allowMethods.push_back("DELETE");
    }
    if (defaults.clientMaxBody == UNSET_SIZE)
        defaults.clientMaxBody = DEFAULT_MAX_BODY;
    if (defaults.session == -1)
        defaults.session = 0;
    if (server.listens.empty()) {
        t_listen listen;
        listen.ip = "0.0.0.0";
        listen.port = "8080";
        server.listens.push_back(listen);
    }
    bool hasRootLocation = false;
    for (size_t i = 0; i < server.locations.size(); ++i) {
        inherit(server.locations[i], defaults);
        if (server.locations[i].name == "/")
            hasRootLocation = true;
    }
    if (!hasRootLocation) {  // a server without "location /" still serves its root
        t_location rootLocation = defaults;
        rootLocation.name = "/";
        server.locations.push_back(rootLocation);
    }
    for (size_t i = 0; i < server.locations.size(); ++i) {
        const t_location &location = server.locations[i];
        if (location.root.empty() && location.alias.empty() && location.redirect.first == 0)
            throw std::runtime_error("location " + location.name +
                                     " has no root (set root in the server or the location)");
    }
}

/* ---------------- blocks ---------------- */

static void evalContext(Node *tree, t_config &config) {
    if (tree->tag == SERVER) {
        if (config.serverFlag)
            throw std::runtime_error("server blocks cannot be nested");
        if (!tree->args.empty())
            throw std::runtime_error("server takes no arguments");
        config.serverFlag = true;
        config.servers.push_back(t_server());
        config.servers.back().line = tree->line;
        config.servers.back().defaults = newLocation("");
    } else if (tree->tag == LOCATION) {
        if (!config.serverFlag)
            throw std::runtime_error("location must be inside a server block");
        if (config.locationFlag)
            throw std::runtime_error("nested locations are not supported");
        if (tree->args.size() != 1 || tree->args[0].empty() || tree->args[0][0] != '/')
            throw std::runtime_error("usage: location /path/ { ... }");
        std::vector<t_location> &locations = config.servers.back().locations;
        for (size_t i = 0; i < locations.size(); ++i)
            if (locations[i].name == tree->args[0])
                throw std::runtime_error("location " + tree->args[0] + " is defined twice");
        config.locationFlag = true;
        locations.push_back(newLocation(tree->args[0]));
    }
    for (size_t i = 0; i < tree->content.size(); ++i)
        evalTree(tree->content[i], config);
    if (tree->tag == SERVER) {
        finalizeServer(config.servers.back());
        config.serverFlag = false;
    } else if (tree->tag == LOCATION)
        config.locationFlag = false;
}

void evalTree(Node *tree, t_config &config) {
    try {
        if (tree->type == DIRECTIVE)
            evalDirective(tree, config);
        else
            evalContext(tree, config);
    } catch (ConfigError &) {
        throw;  // already carries the line of the inner statement
    } catch (std::exception &e) {
        throw ConfigError(atLine(tree->line) + e.what());
    }
}

/* ---------------- whole file: listening sockets and sanity checks ---------------- */

static std::string addressOf(const t_listen &listen) { return listen.ip + ":" + listen.port; }

static bool sharesName(const t_server &a, const t_server &b, std::string &name) {
    if (a.serverNames.empty() && b.serverNames.empty()) {
        name = "";
        return true;
    }
    for (size_t i = 0; i < a.serverNames.size(); ++i)
        for (size_t j = 0; j < b.serverNames.size(); ++j)
            if (a.serverNames[i] == b.serverNames[j]) {
                name = a.serverNames[i];
                return true;
            }
    return false;
}

// One socket per ip:port. Several servers may share it (virtual hosts) as long as each
// can be told apart by its server_name; the same port twice is a configuration error.
static void addToListenGroup(t_config &config, const t_server &server, const t_listen &listen) {
    for (size_t i = 0; i < config.listenGroups.size(); ++i) {
        t_listenGroup &group = config.listenGroups[i];
        if (group.address.port != listen.port)
            continue;
        if (group.address.ip != listen.ip) {
            if (group.address.ip == "0.0.0.0" || listen.ip == "0.0.0.0")
                throw ConfigError(atLine(server.line) + "listen " + addressOf(listen) +
                                  " overlaps with listen " + addressOf(group.address));
            continue;
        }
        for (size_t j = 0; j < group.servers.size(); ++j) {
            std::string name;
            if (sharesName(*group.servers[j], server, name)) {
                std::ostringstream ss;
                ss << atLine(server.line) << "port " << listen.port << " is used twice ("
                   << addressOf(listen) << " is already used by the server on line "
                   << group.servers[j]->line;
                if (name.empty())
                    ss << " and neither server has a server_name)";
                else
                    ss << " with the same server_name " << name << ")";
                throw ConfigError(ss.str());
            }
        }
        group.servers.push_back(&server);
        return;
    }
    t_listenGroup group;
    group.address = listen;
    group.servers.push_back(&server);
    config.listenGroups.push_back(group);
}

static void warnIf(bool condition, const std::string &msg) {
    if (condition)
        log(Level::WARNING, "config: " + msg);
}

static bool isDirectory(const std::string &path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

static void checkPaths(const t_server &server) {
    for (std::map<int, std::string>::const_iterator it = server.errorPages.begin();
         it != server.errorPages.end();
         ++it)
        warnIf(access(it->second.c_str(), R_OK) != 0,
               "error_page " + it->second + " is not readable");
    for (size_t i = 0; i < server.locations.size(); ++i) {
        const t_location  &location = server.locations[i];
        const std::string &dir = location.alias.empty() ? location.root : location.alias;
        warnIf(!dir.empty() && !isDirectory(dir),
               "location " + location.name + ": " + dir + " is not a directory");
        warnIf(!location.uploadStore.empty() && (!isDirectory(location.uploadStore) ||
                                                 access(location.uploadStore.c_str(), W_OK) != 0),
               "upload_store " + location.uploadStore + " is not a writable directory");
        for (std::map<std::string, std::string>::const_iterator it = location.cgi.begin();
             it != location.cgi.end();
             ++it)
        {
            warnIf(access(it->second.c_str(), X_OK) != 0,
                   "cgi_config " + it->first + ": " + it->second + " is not executable");
            warnIf(it->second[0] != '/' && (dir.empty() || dir[0] == '/' ||
                                            dir.find("..") != std::string::npos),
                   "cgi_config " + it->first + ": " + it->second +
                       " is relative, but location " + location.name +
                       "'s directory is not: CGIs will answer 502, use an absolute path");
        }
    }
}

void validateConfig(t_config &config) {
    if (config.servers.empty())
        throw ConfigError("no server block in the configuration file");
    config.listenGroups.clear();
    for (size_t i = 0; i < config.servers.size(); ++i)
        for (size_t j = 0; j < config.servers[i].listens.size(); ++j)
            addToListenGroup(config, config.servers[i], config.servers[i].listens[j]);
}

void warnAboutPaths(const t_config &config) {
    for (size_t i = 0; i < config.servers.size(); ++i)
        checkPaths(config.servers[i]);
}
