#include "parser/Parser.h"
#include <ostream>
namespace compiler {
PredictiveParser::PredictiveParser(const Grammar& grammar, const TableBuildResult& table)
    : grammar_(grammar), table_(table) {}
ParseResult PredictiveParser::parse(Lexer& lexer, std::ostream& derivationOutput,
                                    std::ostream& diagnosticsOutput) const {
    (void)lexer; (void)derivationOutput; (void)diagnosticsOutput;
    // TODO(Member 3): Match terminals by Token::tokenClass, with EOF represented by "$".
    // TODO(Member 3): Emit initial/start and every resulting leftmost sentential form.
    // TODO(Member 3): On errors, synchronize using FOLLOW(nonterminal), consume on terminal mismatch.
    return {};
}
}
