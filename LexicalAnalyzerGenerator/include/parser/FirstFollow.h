#pragma once
#include "Grammar.h"
#include <map>
#include <set>

namespace compiler {
struct FirstFollowSets {
    std::map<GrammarSymbol, std::set<GrammarSymbol>> first;
    std::map<GrammarSymbol, std::set<GrammarSymbol>> follow;
};
class FirstFollow {
public:
    // TODO(Member 2): Compute fixed-point FIRST and FOLLOW; represent epsilon as "\\L" and EOF as "$".
    FirstFollowSets compute(const Grammar& grammar) const;
};
}
