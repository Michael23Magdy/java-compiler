#include "parser/Parser.h"
#include "common/Constants.h"

#include <ostream>
#include <set>

using namespace std;

namespace compiler {

PredictiveParser::PredictiveParser(const Grammar& grammar, const TableBuildResult& table)
    : grammar_(grammar), table_(table) {}

GrammarSymbol PredictiveParser::getTerminal(const Token& token) const {
    if (token.isEOF()) {
        return "$";
    }
    static const set<string> tokenClasses = {
        "id", "num", "assign", "addop", "mulop", "relop"
    };

    if (grammar_.terminals.count(token.value) > 0 && tokenClasses.count(token.value) == 0) {
        return token.value;
    }

    return token.tokenClass;
}

void PredictiveParser::reportError(const string& message, ParseResult& result,
                                   ostream& output) const {
    result.diagnostics.push_back(message);
    output << message << '\n';
}

void PredictiveParser::recordDerivation(const vector<GrammarSymbol>& matched,
                                        const vector<GrammarSymbol>& stack,
                                        ParseResult& result, ostream& output) const {
    vector<GrammarSymbol> form = matched;

    for (int i = (int)stack.size() - 1; i > 0; i--) {
        form.push_back(stack[i]);
    }

    result.derivation.push_back(form);

    if (form.empty()) {
        output << LAMBDA_STR;
    }

    for (size_t i = 0; i < form.size(); i++) {
        if (i > 0) {
            output << ' ';
        }
        output << form[i];
    }
    output << '\n';
}

ParseResult PredictiveParser::parse(Lexer& lexer, std::ostream& derivationOutput,
                                    std::ostream& diagnosticsOutput) const {
    ParseResult result;

    if (!table_.isLL1) {
        reportError("Cannot parse: grammar is not LL(1).", result, diagnosticsOutput);
        for (const string& conflict : table_.conflicts) {
            reportError(conflict, result, diagnosticsOutput);
        }
        return result;
    }

    if (grammar_.startSymbol.empty() || grammar_.nonterminals.count(grammar_.startSymbol) == 0) {
        reportError("Invalid start symbol.", result, diagnosticsOutput);
        return result;
    }

    vector<GrammarSymbol> stack;
    vector<GrammarSymbol> matched;
    stack.push_back("$");
    stack.push_back(grammar_.startSymbol);
    recordDerivation(matched, stack, result, derivationOutput);

    size_t previousErrors = lexer.getErrorHandler().getErrors().size();
    Token lookahead = lexer.getNextToken();
    bool reachedEnd = false;

    while (!stack.empty()) {
        string top = stack.back();
        string input = getTerminal(lookahead);
        string position = "Line " + to_string(lookahead.line)
                        + ", column " + to_string(lookahead.column) + ": ";

        //Both the stack and the input have ended.
        if (top == "$" && lookahead.isEOF()) {
            reachedEnd = true;
            break;
        }

        //The stack is finished, but extra input remains.
        if (top == "$") {
            reportError(position + "Extra token '" + lookahead.value + "' discarded.",
                        result, diagnosticsOutput);
            lookahead = lexer.getNextToken();
            continue;
        }

        //Match a terminal, or assume the expected terminal was missing.
        if (grammar_.terminals.count(top) > 0) {
            stack.pop_back();
            if (top == input) {
                matched.push_back(top);
                lookahead = lexer.getNextToken();
            } else {
                // Keep the current token
                reportError(position + "Missing '" + top + "' before '" + lookahead.value
                            + "', assumed inserted.", result, diagnosticsOutput);
            }
            continue;
        }

        //Missing table entry: discard the token and retry this nonterminal.
        if (table_.cells.count(top) == 0 || table_.cells.at(top).count(input) == 0) {
            if (lookahead.isEOF()) {
                reportError(position + "Unexpected end of input while parsing " + top + ".",
                            result, diagnosticsOutput);
                stack.pop_back();
            } else {
                reportError(position + "Unexpected token '" + lookahead.value
                            + "' while parsing " + top + ", discarded.", result, diagnosticsOutput);
                lookahead = lexer.getNextToken();
            }
            continue;
        }

        const Production& production = table_.cells.at(top).at(input);

        //A FOLLOW token marked "synch", resume after this nonterminal.
        if (production.size() == 1 && production[0] == "synch") {
            reportError(position + "Missing or invalid " + top + " before '"
                        + lookahead.value + "'.", result, diagnosticsOutput);
            stack.pop_back();
            continue;
        }

        //Expand the nonterminal. Push the right-hand side in reverse order.
        stack.pop_back();
        for (int i = (int)production.size() - 1; i >= 0; i--) {
            if (production[i] != LAMBDA_STR) {
                stack.push_back(production[i]);
            }
        }

        // Recovery can remove symbols without a grammar production.
        if (result.diagnostics.empty()) {
            recordDerivation(matched, stack, result, derivationOutput);
        }
    }

    const auto& errors = lexer.getErrorHandler().getErrors();
    for (size_t i = previousErrors; i < errors.size(); i++) {
        const LexicalError& error = errors[i];
        reportError("Lexical error at line " + to_string(error.line)
                    + ", column " + to_string(error.column) + ": " + error.message,
                    result, diagnosticsOutput);
    }

    result.accepted = reachedEnd && result.diagnostics.empty();
    return result;
}

} // namespace compiler
