#include "Parser.hpp"

#include "../Logger/Logger.hpp"
#include "../Utils/Macros.hpp"

#include <exception>

void freeTree(Node *node) {
    for (size_t i = 0; i < node->content.size(); ++i)
        freeTree(node->content[i]);
    delete node;
}

static void setDefaults(t_config &config) {
    config.serverFlag = false;
    config.locationFlag = false;
    config.maxClients = 1024;
    config.clientTimeout = 60;
    config.cgiTimeout = DEFAULT_CGI_TIMEOUT;
    config.logLvl = Level::INFO;
    config.servers.clear();
    config.listenGroups.clear();
}

// Returns true on error (the message is already logged).
bool parseConfigFile(t_config &config, const char *fileName) {
    Node *tree = NULL;
    setDefaults(config);
    try {
        Tokenizer stream(fileName);
        tree = parseTree(stream);
        evalTree(tree, config);
        freeTree(tree);
        tree = NULL;
        validateConfig(config);
    } catch (std::exception &e) {
        if (tree)
            freeTree(tree);
        log(Level::ERROR, std::string(fileName) + ": " + e.what());
        return true;
    }
    return false;
}
