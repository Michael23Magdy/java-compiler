#pragma once
#include "Grammar.h"
#include <string>

namespace compiler {
class GrammarReader {
public:
    // Reads productions of the form LHS ::= SYMBOL ... | SYMBOL ... .
    // A rule may span several lines: a line that does not start with NAME ::= continues the rule above.
    // Terminals must be single-quoted; nonterminals are inferred from all LHS names.
    // A reserved symbol can be written with a backslash: '\|' inside quotes, or \| \= \::= \# outside them.
    // Throws std::runtime_error with a line number for malformed grammar input.
    Grammar readFile(const std::string& path) const;
};
}
