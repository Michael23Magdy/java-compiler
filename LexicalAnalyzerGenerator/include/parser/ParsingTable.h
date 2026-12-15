#pragma once

#include "Grammar.h"
#include "FirstFollow.h"

#include <iosfwd>
#include <map>
#include <string>
#include <vector>

namespace compiler {

struct ParsingTableCell {
    bool isSync = false;
    Production production;
};

struct TableBuildResult {
    std::map<GrammarSymbol, std::map<GrammarSymbol, ParsingTableCell>> cells;
    bool isLL1 = true;
    std::vector<std::string> conflicts;
};

class ParsingTableBuilder {
public:
    TableBuildResult build(const Grammar& grammar, const FirstFollowSets& sets) const;
};

void printParsingTable(const Grammar& grammar, const TableBuildResult& table, std::ostream& out);

} // namespace compiler
