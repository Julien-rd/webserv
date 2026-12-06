#include "Tokenizer.hpp"

#include <cctype>
#include <stdexcept>
#include <string>

Tokenizer::Tokenizer(const char *fileName) : _line(1) {
    _file.open(fileName);
    if (!_file.is_open())
        throw std::runtime_error(std::string("cannot open ") + fileName);
}

Tokenizer::~Tokenizer() {
    if (_file.is_open())
        _file.close();
}

size_t Tokenizer::line() const { return _line; }

static bool isSpecial(int c) { return c == '{' || c == '}' || c == ';'; }

std::string Tokenizer::next() {
    skipBlanksAndComments();
    int c = _file.peek();
    if (c == EOF)
        return "";
    if (isSpecial(c))
        return std::string(1, static_cast<char>(_file.get()));
    std::string token;
    while (c != EOF && !std::isspace(c) && !isSpecial(c) && c != '#') {
        token += static_cast<char>(_file.get());
        c = _file.peek();
    }
    return token;
}

void Tokenizer::skipBlanksAndComments() {
    int c;
    while ((c = _file.peek()) != EOF) {
        if (c == '#') {
            while ((c = _file.peek()) != EOF && c != '\n')
                _file.get();
            continue;
        }
        if (!std::isspace(c))
            return;
        if (c == '\n')
            ++_line;
        _file.get();
    }
}
