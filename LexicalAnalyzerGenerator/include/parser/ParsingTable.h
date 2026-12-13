#pragma once
#include "Grammar.h"
#include "FirstFollow.h"
#include <map>
#include <string>
#include <vector>
#include <iosfwd>

namespace compiler {
struct TableBuildResult {
    std::map<GrammarSymbol, std::map<GrammarSymbol, Production>> cells;
    bool isLL1 = true;
    std::vector<std::string> conflicts;
};
class ParsingTableBuilder {
public:
    // TODO(Member 2): Populate cells from FIRST/FOLLOW; retain all conflict diagnostics.
    TableBuildResult build(const Grammar&, const FirstFollowSets&) const;
};
void printParsingTable(const Grammar&, const TableBuildResult&, std::ostream&);
}
