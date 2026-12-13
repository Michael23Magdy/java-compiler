#pragma once
#include "Grammar.h"
#include "ParsingTable.h"
#include "lexer/Lexer.h"
#include <iosfwd>
#include <vector>

namespace compiler {
struct ParseResult {
    bool accepted = false;
    std::vector<std::vector<GrammarSymbol>> derivation;
    std::vector<std::string> diagnostics;
};
class PredictiveParser {
public:
    PredictiveParser(const Grammar&, const TableBuildResult&);
    // TODO(Member 3): Drive the LL(1) stack from Lexer::getNextToken(), record leftmost sentential forms.
    ParseResult parse(Lexer&, std::ostream& derivationOutput, std::ostream& diagnosticsOutput) const;
private:
    const Grammar& grammar_;
    const TableBuildResult& table_;
    // TODO(Member 3): Implement FOLLOW-based panic-mode synchronization and guaranteed progress.
};
}
