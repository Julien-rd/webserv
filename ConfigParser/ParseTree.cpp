#include "Parser.hpp"
#include "Structs.hpp"

#include <sstream>
#include <stdexcept>

// Turns the token stream into a tree: MAIN -> server blocks -> location blocks, each with
// its directives. Only names are checked here; values are checked in EvalTree.cpp.

typedef std::vector<std::pair<std::string, int> > NameTable;

static NameTable directives;
static NameTable contexts;

static void initTables(void) {
    if (!directives.empty())
        return;
    directives.push_back(std::make_pair("error_page", (int) ERRORPAGE));
    directives.push_back(std::make_pair("log_level", (int) LOGLVL));
    directives.push_back(std::make_pair("return", (int) RETURN));
    directives.push_back(std::make_pair("try_files", (int) TRYFILES));
    directives.push_back(std::make_pair("alias", (int) ALIAS));
    directives.push_back(std::make_pair("index", (int) INDEX));
    directives.push_back(std::make_pair("client_max_body_size", (int) CLIENT_MAX_BODY_SIZE));
    directives.push_back(std::make_pair("client_timeout", (int) CLIENT_TIMEOUT));
    directives.push_back(std::make_pair("cgi_timeout", (int) CGI_TIMEOUT_DIRECTIVE));
    directives.push_back(std::make_pair("root", (int) ROOT));
    directives.push_back(std::make_pair("listen", (int) LISTEN));
    directives.push_back(std::make_pair("server_name", (int) SERVER_NAME));
    directives.push_back(std::make_pair("autoindex", (int) AUTOINDEX));
    directives.push_back(std::make_pair("allow_methods", (int) ALLOWMETHODS));
    directives.push_back(std::make_pair("max_clients", (int) MAX_CLIENTS));
    directives.push_back(std::make_pair("cgi_config", (int) CGI_CONFIG));
    directives.push_back(std::make_pair("upload_store", (int) UPLOAD_STORE));
    directives.push_back(std::make_pair("session", (int) SESSION));
    contexts.push_back(std::make_pair("server", (int) SERVER));
    contexts.push_back(std::make_pair("location", (int) LOCATION));
}

static int lookup(const std::string &name, const NameTable &table) {
    for (size_t i = 0; i < table.size(); ++i)
        if (table[i].first == name)
            return table[i].second;
    return -1;
}

static std::runtime_error syntaxError(size_t line, const std::string &msg) {
    std::ostringstream ss;
    ss << "line " << line << ": " << msg;
    return std::runtime_error(ss.str());
}

static void fillContent(Node *node, Tokenizer &stream);

// Every node is attached to its parent before anything else can throw, so freeing the
// root on error frees everything (no leak on a syntax error).
static Node *attachNode(Node *parent, int type, int tag, const std::vector<std::string> &words,
                        size_t line) {
    Node *node = new Node();
    node->type = type;
    node->tag = tag;
    node->line = line;
    try {
        parent->content.push_back(node);
    } catch (...) {
        delete node;
        throw;
    }
    node->args.assign(words.begin() + 1, words.end());
    return node;
}

static void addDirective(Node *parent, const std::vector<std::string> &words, size_t line) {
    if (words.empty())
        throw syntaxError(line, "unexpected ';'");
    int tag = lookup(words[0], directives);
    if (tag == -1) {
        if (lookup(words[0], contexts) != -1)
            throw syntaxError(line, "'" + words[0] + "' needs a { } block");
        throw syntaxError(line, "unknown directive '" + words[0] + "'");
    }
    attachNode(parent, DIRECTIVE, tag, words, line);
}

static void addContext(Node *parent, Tokenizer &stream, const std::vector<std::string> &words,
                       size_t line) {
    if (words.empty())
        throw syntaxError(line, "'{' without a block name");
    int tag = lookup(words[0], contexts);
    if (tag == -1)
        throw syntaxError(line, "unknown block '" + words[0] + "'");
    fillContent(attachNode(parent, CONTEXT, tag, words, line), stream);
}

static void fillContent(Node *node, Tokenizer &stream) {
    std::vector<std::string> words;
    size_t                   line = stream.line();

    while (true) {
        std::string token = stream.next();
        if (token.empty()) {  // end of file
            if (!words.empty())
                throw syntaxError(line, "'" + words[0] + "' is missing a ';'");
            if (node->tag != MAIN)
                throw syntaxError(node->line, "block is never closed (missing '}')");
            return;
        }
        if (token == "{") {
            addContext(node, stream, words, words.empty() ? stream.line() : line);
            words.clear();
        } else if (token == ";") {
            addDirective(node, words, words.empty() ? stream.line() : line);
            words.clear();
        } else if (token == "}") {
            if (!words.empty())
                throw syntaxError(line, "'" + words[0] + "' is missing a ';'");
            if (node->tag == MAIN)
                throw syntaxError(stream.line(), "'}' without an open block");
            return;
        } else {
            if (words.empty())
                line = stream.line();
            words.push_back(token);
        }
    }
}

Node *parseTree(Tokenizer &stream) {
    initTables();
    Node *base = new Node();
    base->tag = MAIN;
    base->type = CONTEXT;
    base->line = 0;
    try {
        fillContent(base, stream);
    } catch (...) {
        freeTree(base);
        throw;
    }
    return base;
}
