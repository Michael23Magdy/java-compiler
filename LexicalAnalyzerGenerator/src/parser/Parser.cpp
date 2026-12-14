#include "parser/Parser.h"
#include "common/Constants.h"

#include <ostream>
#include <set>
#include <type_traits>

using namespace std;

namespace compiler {

// Keep the old table readable until ParsingTable.h switches to ParsingTableCell.
template <typename Cell>
static void readCell(const Cell& cell, bool& isSync, Production& production) {
    if constexpr (is_same_v<Cell, Production>) {
        isSync = cell.size() == 1 && cell[0] == "synch";
        production = cell;
    } else {
        isSync = cell.isSync;
        production = cell.production;
    }
}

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

void PredictiveParser::reportError(const string& problem, const string& action,
                                   ParseResult& result, ostream& output) const {
    string message = problem + " Action: " + action;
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
        reportError("Grammar is not LL(1).", "Stopped before parsing.", result, diagnosticsOutput);
        for (const string& conflict : table_.conflicts) {
            reportError(conflict, "Rejected the conflicting table.", result, diagnosticsOutput);
        }
        return result;
    }

    if (grammar_.startSymbol.empty() || grammar_.nonterminals.count(grammar_.startSymbol) == 0) {
        reportError("Invalid start symbol.", "Stopped before parsing.", result, diagnosticsOutput);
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

        // Both the stack and the input have ended.
        if (top == "$" && lookahead.isEOF()) {
            reachedEnd = true;
            break;
        }

        // The stack is finished, but extra input remains.
        if (top == "$") {
            reportError(position + "Extra token '" + lookahead.value + "' after the program.",
                        "Discarded '" + lookahead.value + "'.", result, diagnosticsOutput);
            lookahead = lexer.getNextToken();
            continue;
        }

        string found = lookahead.isEOF() ? "end of input" : "'" + lookahead.value + "'";

        // Match a terminal, or insert the missing terminal without advancing the lexer.
        if (grammar_.terminals.count(top) > 0) {
            stack.pop_back();
            if (top == input) {
                matched.push_back(top);
                lookahead = lexer.getNextToken();
            } else {
                reportError(position + "Missing '" + top + "' before " + found + ".",
                            "Inserted '" + top + "' without consuming input.",
                            result, diagnosticsOutput);
            }
            continue;
        }

        // A missing entry has the same meaning as an empty, non-sync cell.
        bool isSync = false;
        Production production;
        if (table_.cells.count(top) > 0 && table_.cells.at(top).count(input) > 0) {
            readCell(table_.cells.at(top).at(input), isSync, production);
        }

        // Check synchronization first because a sync cell can have an empty production.
        if (isSync) {
            reportError(position + "Missing or invalid " + top + " before " + found + ".",
                        "Popped " + top + " to synchronize without consuming input.",
                        result, diagnosticsOutput);
            stack.pop_back();
            continue;
        }

        if (production.empty()) {
            if (lookahead.isEOF()) {
                reportError(position + "Unexpected end of input while parsing " + top + ".",
                            "Popped " + top + " because no input remains.",
                            result, diagnosticsOutput);
                stack.pop_back();
            } else {
                reportError(position + "Unexpected token " + found + " while parsing " + top + ".",
                            "Discarded " + found + " to retry " + top + ".",
                            result, diagnosticsOutput);
                lookahead = lexer.getNextToken();
            }
            continue;
        }

        // Expand the production in reverse order. Epsilon pushes nothing.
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
                    + ", column " + to_string(error.column) + ": " + error.message + ".",
                    string("Lexer discarded '") + error.invalidChar + "'.", result, diagnosticsOutput);
    }

    result.accepted = reachedEnd && result.diagnostics.empty();
    return result;
}

} // namespace compiler
