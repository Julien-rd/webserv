#include "Parser.hpp"

#include <iostream>

// ./webserv -t [config]: prints what was understood from the configuration file.

static std::string join(const std::vector<std::string> &items, const char *empty) {
    if (items.empty())
        return empty;
    std::string out;
    for (size_t i = 0; i < items.size(); ++i)
        out += (i ? " " : "") + items[i];
    return out;
}

static void printLocation(const t_location &l) {
    std::cout << "    location " << l.name << "\n";
    if (l.redirect.first)
        std::cout << "      return        " << l.redirect.first << " " << l.redirect.second << "\n";
    if (!l.alias.empty())
        std::cout << "      alias         " << l.alias << "\n";
    else
        std::cout << "      root          " << l.root << "\n";
    std::cout << "      index         " << join(l.index, "-") << "\n"
              << "      autoindex     " << (l.autoindex == 1 ? "on" : "off") << "\n"
              << "      allow_methods " << join(l.allowMethods, "-") << "\n"
              << "      body limit    " << l.clientMaxBody << " bytes\n";
    for (std::map<std::string, std::string>::const_iterator it = l.cgi.begin(); it != l.cgi.end();
         ++it)
        std::cout << "      cgi           " << it->first << " -> " << it->second << "\n";
    if (!l.uploadStore.empty())
        std::cout << "      upload_store  " << l.uploadStore << "\n";
    if (l.session == 1)
        std::cout << "      session       on\n";
}

void printConfig(const t_config &config) {
    std::cout << "max_clients " << config.maxClients << ", client_timeout "
              << config.clientTimeout << "s, cgi_timeout " << config.cgiTimeout << "s\n";
    for (size_t i = 0; i < config.listenGroups.size(); ++i) {
        const t_listenGroup &group = config.listenGroups[i];
        std::cout << "\nlisten " << group.address.ip << ":" << group.address.port << "\n";
        for (size_t j = 0; j < group.servers.size(); ++j) {
            const t_server &s = *group.servers[j];
            std::cout << "  server (line " << s.line << ")"
                      << (j == 0 ? " [default for this port]" : "")
                      << "  server_name: " << join(s.serverNames, "-") << "\n";
            for (std::map<int, std::string>::const_iterator it = s.errorPages.begin();
                 it != s.errorPages.end();
                 ++it)
                std::cout << "    error_page " << it->first << " " << it->second << "\n";
            for (size_t k = 0; k < s.locations.size(); ++k)
                printLocation(s.locations[k]);
        }
    }
}
