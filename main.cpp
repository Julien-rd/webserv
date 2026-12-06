#include "ConfigParser/Parser.hpp"
#include "ConfigParser/Structs.hpp"
#include "Logger/Logger.hpp"
#include "Poller/Poller.hpp"
#include "ServerManager/ServerManager.hpp"
#include "Utils/structs/ServerManagerContext.hpp"

#include <csignal>
#include <cstring>
#include <exception>
#include <iostream>
#include <sys/stat.h>
#include <unistd.h>

volatile sig_atomic_t serverRunning = 1;

// First Ctrl-C: leave the loop and shut down cleanly. A second one kills the process.
void signalHandler(int sig) {
    serverRunning = 0;
    signal(sig, SIG_DFL);
}

static void usage(void) {
    std::cerr << "Usage: ./webserv [-t] [config_file] [--log-level=debug|info|warning|error]\n"
              << "  config_file  defaults to " DEFAULT_CONFIG_PATH "\n"
              << "  -t           only check the configuration and print what was understood\n";
}

static bool parseLogLevelArg(const std::string &arg, Level::Value &outLevel) {
    const std::string prefix = "--log-level=";
    if (arg.compare(0, prefix.size(), prefix) != 0)
        return false;
    std::string value = arg.substr(prefix.size());
    if (value == "debug")
        outLevel = Level::DEBUG;
    else if (value == "info")
        outLevel = Level::INFO;
    else if (value == "warning")
        outLevel = Level::WARNING;
    else if (value == "error")
        outLevel = Level::ERROR;
    else
        return false;
    return true;
}

static bool readableFile(const char *path) {
    struct stat st;
    if (stat(path, &st) == -1 || !S_ISREG(st.st_mode) || access(path, R_OK) == -1) {
        log(Level::ERROR, std::string(path) + " is not a readable file");
        return false;
    }
    return true;
}

int main(int argc, char **argv) {
    const char  *configPath = DEFAULT_CONFIG_PATH;
    bool         configGiven = false;
    bool         checkOnly = false;
    bool         levelFromArgs = false;
    Level::Value argLevel = Level::INFO;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "-t") == 0)
            checkOnly = true;
        else if (std::strncmp(argv[i], "--log-level=", 12) == 0) {
            if (!parseLogLevelArg(argv[i], argLevel))
                return usage(), 1;
            levelFromArgs = true;
        } else if (argv[i][0] == '-' || configGiven)
            return usage(), 1;
        else {
            configPath = argv[i];
            configGiven = true;
        }
    }

    t_config config;
    Logger::getInstance().setLevel(Level::INFO);
    if (!readableFile(configPath) || parseConfigFile(config, configPath))
        return 1;
    Logger::getInstance().setLevel(levelFromArgs ? argLevel : config.logLvl);
    if (checkOnly) {
        printConfig(config);
        std::cout << "\n" << configPath << ": configuration OK\n";
        return 0;
    }
    warnAboutPaths(config);

    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);
    signal(SIGPIPE, SIG_IGN);  // send() on a closed socket returns -1 instead of killing us

    Poller poller;
    if (poller.createEpoll() != 0)
        return 1;
    t_serverManagerContext context = {
        config, poller.getEpfd(), poller.getReadyEventsCountRef(), poller.getTriggeredEventsRef()};
    ServerManager serverManager(context);
    if (serverManager.init())
        return 1;

    while (serverRunning) {
        try {
            poller.epollWait(serverManager.pollTimeout());
            serverManager.loopReadyEvents();
        } catch (std::exception &e) {  // e.g. std::bad_alloc: shut down cleanly instead of crashing
            log(Level::ERROR, e.what());
            return 1;
        }
    }
    std::cerr << "\n";
    log(Level::INFO, "Shutting Webserver down");
    return 0;
}
