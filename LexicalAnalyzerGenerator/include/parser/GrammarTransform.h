#pragma once
#include "Grammar.h"
#include <string>
#include <vector>

namespace compiler {
struct GrammarTransformResult {
    Grammar grammar;
    std::vector<std::string> notes;
};
class GrammarTransform {
public:
    // Removes indirect and immediate left recursion, then left-factors.
    // New nonterminals are named after their source with primes added (E', E'', ...).
    GrammarTransformResult makePredictive(const Grammar& grammar) const;
};
}
