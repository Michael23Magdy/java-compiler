#pragma once
#include "Grammar.h"
#include <string>

namespace compiler {
class GrammarReader {
public:
    // Reads productions of the form LHS ::= SYMBOL ... | SYMBOL ... .
    // Terminals must be single-quoted; nonterminals are inferred from all LHS names.
    // Throws std::runtime_error with a line number for malformed grammar input.
    Grammar readFile(const std::string& path) const;
};
}
