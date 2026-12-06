#pragma once

#include <cstddef>
#include <fstream>
#include <string>

// Splits the configuration file into words and the three special tokens '{', '}' and ';'.
// '#' starts a comment that runs to the end of the line.
class Tokenizer {
  public:
    Tokenizer(const char *fileName);
    ~Tokenizer();

    std::string next();        // "" once the end of the file is reached
    size_t      line() const;  // line of the token returned last

  private:
    std::ifstream _file;
    size_t        _line;

    void skipBlanksAndComments();
};
