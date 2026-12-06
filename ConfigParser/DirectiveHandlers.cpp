#include "../Utils/Macros.hpp"
#include "Parser.hpp"
#include "Structs.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <stdexcept>
#include <vector>

static void expectArgs(const Args &args, size_t min, size_t max, const char *usage) {
    if (args.size() < min || args.size() > max)
        throw std::runtime_error(std::string("usage: ") + usage);
}

static void setOnce(std::string &field, const std::string &value, const char *name) {
    if (!field.empty())
        throw std::runtime_error(std::string(name) + " is set twice");
    field = value;
}

// Unsigned decimal without sign, spaces or overflow.
static bool toUnsigned(const std::string &s, unsigned long max, unsigned long &out) {
    if (s.empty() || s.size() > 10 || s.find_first_not_of("0123456789") != std::string::npos)
        return false;
    out = std::strtoul(s.c_str(), NULL, 10);
    return out <= max;
}

static bool parseOnOff(const std::string &value, int &out) {
    if (value == "on")
        out = 1;
    else if (value == "off")
        out = 0;
    else
        return false;
    return true;
}

/* ---------------- global ---------------- */

void parseLogLvl(const Args &args, Level::Value &logLvl) {
    expectArgs(args, 1, 1, "log_level debug|info|warning|error;");
    const std::string &value = args[0];
    if (value == "debug")
        logLvl = Level::DEBUG;
    else if (value == "info")
        logLvl = Level::INFO;
    else if (value == "warning")
        logLvl = Level::WARNING;
    else if (value == "error" || value == "default")
        logLvl = Level::ERROR;
    else
        throw std::runtime_error("log_level must be debug, info, warning or error");
}

void parseNumber(const Args &args, unsigned int &number, unsigned int min, unsigned int max) {
    expectArgs(args, 1, 1, "<directive> <number>;");
    unsigned long value;
    if (!toUnsigned(args[0], max, value) || value < min)
        throw std::runtime_error("'" + args[0] + "' is not a number in the allowed range");
    number = static_cast<unsigned int>(value);
}

/* ---------------- server only ---------------- */

static bool validIPv4(const std::string &ip) {
    size_t start = 0;
    for (int part = 0; part < 4; ++part) {
        size_t end = ip.find('.', start);
        if ((part < 3) != (end != std::string::npos))
            return false;
        size_t        len = (end == std::string::npos ? ip.size() : end) - start;
        unsigned long byte;
        if (len == 0 || len > 3 || !toUnsigned(ip.substr(start, len), 255, byte))
            return false;
        start = end + 1;
    }
    return true;
}

// listen 8080;  listen 127.0.0.1:8080;  listen localhost:8080;  listen *:8080;
void parseListen(const Args &args, t_server &server) {
    expectArgs(args, 1, 1, "listen [ip:]port;");
    t_listen    listen;
    std::string port = args[0];
    size_t      colon = args[0].rfind(':');
    listen.ip = "0.0.0.0";
    if (colon != std::string::npos) {
        listen.ip = args[0].substr(0, colon);
        port = args[0].substr(colon + 1);
        if (listen.ip == "*")
            listen.ip = "0.0.0.0";
        else if (listen.ip == "localhost")
            listen.ip = "127.0.0.1";
        else if (!validIPv4(listen.ip))
            throw std::runtime_error("listen: '" + listen.ip +
                                     "' is not an IPv4 address (or localhost / *)");
    }
    unsigned long value;
    if (!toUnsigned(port, 65535, value) || value == 0)
        throw std::runtime_error("listen: '" + args[0] + "' needs a port between 1 and 65535");
    listen.port = port;
    for (size_t i = 0; i < server.listens.size(); ++i)
        if (server.listens[i].ip == listen.ip && server.listens[i].port == listen.port)
            throw std::runtime_error("listen " + listen.ip + ":" + port +
                                     " appears twice in this server");
    server.listens.push_back(listen);
}

void parseServerName(const Args &args, t_server &server) {
    expectArgs(args, 1, 64, "server_name name [name ...];");
    for (size_t i = 0; i < args.size(); ++i) {
        std::string name = args[i];
        for (size_t j = 0; j < name.size(); ++j)
            name[j] = static_cast<char>(std::tolower(static_cast<unsigned char>(name[j])));
        if (name.find_first_of(":/") != std::string::npos)
            throw std::runtime_error("server_name '" + args[i] + "' must be a host name only");
        if (std::find(server.serverNames.begin(), server.serverNames.end(), name) !=
            server.serverNames.end())
            throw std::runtime_error("server_name '" + args[i] + "' is listed twice");
        server.serverNames.push_back(name);
    }
}

// error_page 404 [405 ...] path/to/page.html;
void parseErrorPages(const Args &args, t_server &server) {
    expectArgs(args, 2, 32, "error_page code [code ...] file;");
    for (size_t i = 0; i + 1 < args.size(); ++i) {
        unsigned long code;
        if (!toUnsigned(args[i], 599, code) || code < 400)
            throw std::runtime_error("error_page: '" + args[i] + "' is not a 4xx/5xx status code");
        server.errorPages[static_cast<int>(code)] = args.back();
    }
}

/* ---------------- server or location ---------------- */

// client_max_body_size 512;  4K;  10M;  1G;   0 = no limit (up to MAX_BODY_LIMIT)
void parseMaxBody(const Args &args, t_location &location) {
    expectArgs(args, 1, 1, "client_max_body_size <bytes>[K|M|G];");
    if (location.clientMaxBody != UNSET_SIZE)
        throw std::runtime_error("client_max_body_size is set twice");
    std::string   value = args[0];
    unsigned long unit = 1;
    char          last = value.empty() ? '\0' : value[value.size() - 1];
    if (last == 'k' || last == 'K')
        unit = 1024;
    else if (last == 'm' || last == 'M')
        unit = 1024 * 1024;
    else if (last == 'g' || last == 'G')
        unit = 1024 * 1024 * 1024;
    if (unit != 1)
        value.erase(value.size() - 1);
    unsigned long number;
    if (!toUnsigned(value, MAX_BODY_LIMIT, number) || number > MAX_BODY_LIMIT / unit)
        throw std::runtime_error("client_max_body_size: '" + args[0] +
                                 "' must be a size of at most 1G (e.g. 512, 4K, 10M)");
    location.clientMaxBody = number == 0 ? MAX_BODY_LIMIT : number * unit;
}

void parseRoot(const Args &args, t_location &location) {
    expectArgs(args, 1, 1, "root directory;");
    if (!location.alias.empty())
        throw std::runtime_error("root and alias cannot be used in the same block");
    setOnce(location.root, args[0], "root");
}

void parseAlias(const Args &args, t_location &location) {
    expectArgs(args, 1, 1, "alias directory;");
    if (!location.root.empty())
        throw std::runtime_error("root and alias cannot be used in the same block");
    setOnce(location.alias, args[0], "alias");
}

// index a.html [b.html ...];   (try_files is accepted as a synonym)
void parseIndex(const Args &args, t_location &location) {
    expectArgs(args, 1, 16, "index file [file ...];");
    for (size_t i = 0; i < args.size(); ++i) {
        if (args[i].find('/') != std::string::npos)
            throw std::runtime_error("index: '" + args[i] + "' must be a file name, not a path");
        location.index.push_back(args[i]);
    }
}

void parseAutoindex(const Args &args, t_location &location) {
    expectArgs(args, 1, 1, "autoindex on|off;");
    if (!parseOnOff(args[0], location.autoindex))
        throw std::runtime_error("autoindex must be on or off");
}

// return 301 /new/;   return http://example.com;   return 403;
void parseReturn(const Args &args, t_location &location) {
    expectArgs(args, 1, 2, "return code [url];  or  return url;");
    if (location.redirect.first != 0)
        throw std::runtime_error("return is set twice");
    unsigned long code;
    if (args.size() == 1 && !toUnsigned(args[0], 999, code)) {
        location.redirect = std::make_pair(302, args[0]);  // return url;
        return;
    }
    if (!toUnsigned(args[0], 599, code))
        throw std::runtime_error("return: '" + args[0] + "' is not a status code");
    bool isRedirect = code == 301 || code == 302 || code == 303 || code == 307 || code == 308;
    if (isRedirect && args.size() != 2)
        throw std::runtime_error("return: a redirect needs a URL");
    if (!isRedirect && (code < 400 || args.size() != 1))
        throw std::runtime_error("return: use 301/302/303/307/308 with a URL, or a 4xx/5xx code alone");
    location.redirect = std::make_pair(static_cast<int>(code), isRedirect ? args[1] : "");
}

void parseAllowMethods(const Args &args, t_location &location) {
    expectArgs(args, 1, 3, "allow_methods GET|POST|DELETE ...;");
    if (!location.allowMethods.empty())
        throw std::runtime_error("allow_methods is set twice");
    for (size_t i = 0; i < args.size(); ++i) {
        if (args[i] != "GET" && args[i] != "POST" && args[i] != "DELETE")
            throw std::runtime_error("allow_methods: '" + args[i] + "' (use GET, POST, DELETE)");
        if (std::find(location.allowMethods.begin(), location.allowMethods.end(), args[i]) !=
            location.allowMethods.end())
            throw std::runtime_error("allow_methods: " + args[i] + " is listed twice");
        location.allowMethods.push_back(args[i]);
    }
}

// cgi_config .py /usr/bin/python3;
void parseCGIConfig(const Args &args, t_location &location) {
    expectArgs(args, 2, 2, "cgi_config .extension /path/to/interpreter;");
    if (args[0].size() < 2 || args[0][0] != '.' || args[0].find('/') != std::string::npos)
        throw std::runtime_error("cgi_config: '" + args[0] + "' is not an extension like .py");
    if (args[1].find('/') == std::string::npos)
        throw std::runtime_error("cgi_config: '" + args[1] +
                                 "' must be a path like /usr/bin/python3 (PATH is not searched)");
    if (location.cgi.count(args[0]))
        throw std::runtime_error("cgi_config: " + args[0] + " is configured twice");
    location.cgi[args[0]] = args[1];
}

void parseUploadStore(const Args &args, t_location &location) {
    expectArgs(args, 1, 1, "upload_store directory;");
    setOnce(location.uploadStore, args[0], "upload_store");
}

void parseSession(const Args &args, t_location &location) {
    expectArgs(args, 1, 1, "session on|off;");
    if (!parseOnOff(args[0], location.session))
        throw std::runtime_error("session must be on or off");
}
