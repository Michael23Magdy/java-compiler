#pragma once
#include "Grammar.h"
#include <string>

namespace compiler {
class GrammarReader {
public:
    // TODO(Member 1): Parse LHS ::= alternatives, quoted terminals, escapes, comments, and \L.
    Grammar readFile(const std::string& path) const;
};
}
