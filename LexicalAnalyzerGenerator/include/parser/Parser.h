#pragma once

#include "Grammar.h"
#include "ParsingTable.h"
#include "lexer/Lexer.h"

#include <iosfwd>
#include <string>
#include <utility>
#include <vector>

namespace compiler {

struct ParseResult {
    bool accepted = false;
    std::vector<std::vector<GrammarSymbol>> derivation;
    std::vector<std::string> diagnostics;
};

class PredictiveParser {
public:
    PredictiveParser(const Grammar& grammar, const TableBuildResult& table);

    ParseResult parse(Lexer& lexer, std::ostream& derivationOutput,
                      std::ostream& diagnosticsOutput) const;

private:
    const Grammar& grammar_;
    const TableBuildResult& table_;

    // The terminals a token can match: its exact text and its token class.
    std::pair<GrammarSymbol, GrammarSymbol> getTerminals(const Token& token) const;

    void recordDerivation(const std::vector<GrammarSymbol>& matched,
                          const std::vector<GrammarSymbol>& stack,
                          ParseResult& result, std::ostream& output) const;

    void reportError(const std::string& problem, const std::string& action,
                     ParseResult& result, std::ostream& output) const;
};

} // namespace compiler
