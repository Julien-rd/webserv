#pragma once
#include "Structs.hpp"
#include "Tokenizer.hpp"

#include <stdexcept>
#include <string>
#include <vector>

#define DEFAULT_CONFIG_PATH "config/default.conf"

typedef std::vector<std::string> Args;

/* DirectiveHandlers.cpp: each one validates its arguments and throws std::runtime_error */
void parseLogLvl(const Args &args, Level::Value &logLvl);
void parseNumber(const Args &args, unsigned int &number, unsigned int min, unsigned int max);
void parseListen(const Args &args, t_server &server);
void parseServerName(const Args &args, t_server &server);
void parseErrorPages(const Args &args, t_server &server);
void parseMaxBody(const Args &args, t_location &location);
void parseRoot(const Args &args, t_location &location);
void parseAlias(const Args &args, t_location &location);
void parseIndex(const Args &args, t_location &location);
void parseAutoindex(const Args &args, t_location &location);
void parseReturn(const Args &args, t_location &location);
void parseAllowMethods(const Args &args, t_location &location);
void parseCGIConfig(const Args &args, t_location &location);
void parseUploadStore(const Args &args, t_location &location);
void parseSession(const Args &args, t_location &location);

/* Lookup.cpp: request routing helpers */
const t_server   *findServer(const t_listenGroup &group, const std::string &hostHeader);
const t_location *findLocation(const t_server &server, const std::string &path);
bool              isMethodAllowed(const t_location &location, const std::string &method);
std::string       allowedMethodsList(const t_location *location);

/* Globals */
Node *parseTree(Tokenizer &stream);
void  freeTree(Node *node);
void  evalTree(Node *tree, t_config &evalData);
void  validateConfig(t_config &config);
void  warnAboutPaths(const t_config &config);
bool  parseConfigFile(t_config &config, const char *fileName);
void  printConfig(const t_config &config);
