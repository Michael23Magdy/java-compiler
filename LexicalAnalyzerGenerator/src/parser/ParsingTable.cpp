#include "parser/ParsingTable.h"
#include <ostream>
namespace compiler {
TableBuildResult ParsingTableBuilder::build(const Grammar& grammar, const FirstFollowSets& sets) const {
    (void)grammar; (void)sets;
    // TODO(Member 2): Insert production for each FIRST(rhs) terminal and FOLLOW(lhs) when nullable.
    return {};
}
void printParsingTable(const Grammar& grammar, const TableBuildResult& table, std::ostream& out) {
    (void)grammar; (void)table; (void)out;
    // TODO(Member 2): Print a readable row/column table, including empty cells.
}
}
