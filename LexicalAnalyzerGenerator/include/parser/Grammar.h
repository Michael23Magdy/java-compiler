#pragma once

#include <string>
#include <vector>
#include <map>
#include <set>

namespace compiler {
using GrammarSymbol = std::string;
using Production = std::vector<GrammarSymbol>;
// Epsilon is stored as a one-symbol production containing this marker.
inline constexpr const char* GrammarEpsilon = "\\L";
inline constexpr const char* GrammarEndMarker = "$";
struct Grammar {
    GrammarSymbol startSymbol;
    std::set<GrammarSymbol> nonterminals;
    std::set<GrammarSymbol> terminals;
    std::map<GrammarSymbol, std::vector<Production>> productions;
};
}
