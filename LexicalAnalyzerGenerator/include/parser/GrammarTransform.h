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
    // TODO(Member 4 / bonus): Eliminate indirect and immediate left recursion, then left-factor.
    // Preserve language and ordering; create deterministic fresh nonterminal names.
    GrammarTransformResult makePredictive(const Grammar& grammar) const;
};
}
