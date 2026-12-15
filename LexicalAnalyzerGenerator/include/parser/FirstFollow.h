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
    FirstFollowSets compute(const Grammar& grammar) const;
};
}
