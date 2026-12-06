#include "Parser.hpp"

#include <algorithm>
#include <cctype>

// Virtual host selection: the Host header (without its port) is compared with every
// server_name of the servers sharing the socket. No match -> the first server (default).
const t_server *findServer(const t_listenGroup &group, const std::string &hostHeader) {
    std::string host = hostHeader;
    if (!host.empty() && host[0] != '[') {  // strip ":port" (IPv6 literals are not supported)
        size_t colon = host.find(':');
        if (colon != std::string::npos)
            host.erase(colon);
    }
    if (!host.empty() && host[host.size() - 1] == '.')
        host.erase(host.size() - 1);
    for (size_t i = 0; i < host.size(); ++i)
        host[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(host[i])));
    for (size_t i = 0; i < group.servers.size(); ++i) {
        const std::vector<std::string> &names = group.servers[i]->serverNames;
        if (std::find(names.begin(), names.end(), host) != names.end())
            return group.servers[i];
    }
    return group.servers[0];
}

// Longest prefix match. Every server has a "/" location, so this never fails.
const t_location *findLocation(const t_server &server, const std::string &path) {
    const t_location *best = NULL;
    for (size_t i = 0; i < server.locations.size(); ++i) {
        const std::string &name = server.locations[i].name;
        if (path.compare(0, name.size(), name) != 0)
            continue;
        if (!best || name.size() > best->name.size())
            best = &server.locations[i];
    }
    return best;
}

bool isMethodAllowed(const t_location &location, const std::string &method) {
    return std::find(location.allowMethods.begin(), location.allowMethods.end(), method) !=
           location.allowMethods.end();
}

std::string allowedMethodsList(const t_location *location) {
    if (!location)
        return "GET, POST, DELETE";
    std::string list;
    for (size_t i = 0; i < location->allowMethods.size(); ++i) {
        if (i)
            list += ", ";
        list += location->allowMethods[i];
    }
    return list;
}
