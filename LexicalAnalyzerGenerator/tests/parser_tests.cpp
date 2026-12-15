// From LexicalAnalyzerGenerator, compile and run with:
// g++ -std=c++17 -Iinclude tests/parser_tests.cpp src/parser/Parser.cpp src/{input,regex,automata,generator,lexer}/*.cpp -o /tmp/parser_tests
// /tmp/parser_tests
#include "parser/Parser.h"
#include "common/Constants.h"
#include "input/RulesReader.h"
#include "input/RulesParser.h"
#include "regex/RegexParser.h"
#include "automata/NFAConstructor.h"
#include "automata/NFAMerger.h"
#include "automata/DFABuilder.h"
#include "automata/DFAMinimizer.h"

#include <iostream>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

using namespace std;
using namespace compiler;

// Build the real Phase 1 lexer table once for all the tests.
TransitionTable buildLexerTable() {
    auto lines = RulesReader().readLines("input/lexical_rules.txt");
    auto rules = RulesParser().parse(lines);
    vector<NFA> nfas;

    for (const Rule& rule : rules) {
        auto tree = RegexParser().parse(rule.expression);
        nfas.push_back(NFAConstructor().buildFromAST(tree, rule.name, rule.priority));
    }

    NFA combined = NFAMerger().merge(nfas);
    DFA dfa = DFABuilder().build(combined);
    return TransitionTable::fromDFA(DFAMinimizer().minimize(dfa));
}

// Allow the tests to run before and after the switch to ParsingTableCell.
template <typename Cell>
void setCell(Cell& cell, const Production& production, bool isSync = false) {
    if constexpr (is_same_v<Cell, Production>) {
        cell = isSync ? Production{"synch"} : production;
    } else {
        cell.isSync = isSync;
        cell.production = production;
    }
}

// Small grammar for testing Parser.cpp independently of the table builder.
// P -> { L }
// L -> id = E ; L | epsilon
// E -> num | id
TableBuildResult buildParsingTable() {
    TableBuildResult table;
    setCell(table.cells["P"]["{"], {"{", "L", "}"});
    setCell(table.cells["L"]["id"], {"id", "=", "E", ";", "L"});
    setCell(table.cells["L"]["}"], {LAMBDA_STR});
    setCell(table.cells["E"]["num"], {"num"});
    setCell(table.cells["E"]["id"], {"id"});

    // FOLLOW(P) contains $ and FOLLOW(E) contains the semicolon.
    setCell(table.cells["P"]["$"], {}, true);
    setCell(table.cells["E"][";"], {}, true);

    // This explicitly empty cell should discard '+' just like an absent entry.
    setCell(table.cells["E"]["addop"], {});
    return table;
}

struct TestCase {
    string name;
    string source;
    vector<string> expectedErrors;  // One fragment per error, in order. Empty means valid.
    string expectedDerivation = "";
};

bool runTest(const PredictiveParser& parser, Lexer& lexer, const TestCase& test) {
    lexer.setSource(test.source);
    ostringstream derivation;
    ostringstream errors;
    ParseResult result = parser.parse(lexer, derivation, errors);

    bool shouldAccept = test.expectedErrors.empty();
    bool passed = result.accepted == shouldAccept;

    if (result.diagnostics.size() != test.expectedErrors.size()) {
        passed = false;
    } else {
        for (size_t i = 0; i < test.expectedErrors.size(); i++) {
            if (result.diagnostics[i].find(test.expectedErrors[i]) == string::npos) {
                passed = false;
            }
        }
    }

    // Check that the printed diagnostics agree with the returned result.
    string messages;
    for (const string& message : result.diagnostics) {
        if (message.find(" Action: ") == string::npos) {
            passed = false;
        }
        messages += message + "\n";
    }
    if (errors.str() != messages) {
        passed = false;
    }

    if (!test.expectedDerivation.empty() && derivation.str() != test.expectedDerivation) {
        passed = false;
    }

    if (passed) {
        cout << "[PASS] " << test.name << '\n';
    } else {
        cout << "[FAIL] " << test.name << "\nInput: " << test.source
             << "\nExpected acceptance: " << shouldAccept
             << "\nActual acceptance: " << result.accepted << "\nExpected errors:\n";
        for (const string& error : test.expectedErrors) {
            cout << error << '\n';
        }
        cout << "Returned errors:\n" << messages << "Printed errors:\n" << errors.str()
             << "Expected derivation:\n" << test.expectedDerivation
             << "Actual derivation:\n" << derivation.str();
    }
    return passed;
}

int main() {
    Lexer lexer(buildLexerTable());
    Grammar grammar;
    grammar.startSymbol = "P";
    grammar.nonterminals = {"P", "L", "E"};
    grammar.terminals = {"{", "}", "id", "=", "num", ";"};
    TableBuildResult table = buildParsingTable();
    PredictiveParser parser(grammar, table);

    vector<TestCase> tests = {
        {"Leftmost derivation", "{x = 5;}", {},
         "P\n"
         "{ L }\n"
         "{ id = E ; L }\n"
         "{ id = num ; L }\n"
         "{ id = num ; }\n"},
        {"Multiple assignments", "{x=5; y=x;}", {}},
        {"Identifier named num", "{x=num;}", {},
         "P\n{ L }\n{ id = E ; L }\n{ id = id ; L }\n{ id = id ; }\n"},
        {"Empty block uses epsilon", "{}", {}, "P\n{ L }\n{ }\n"},

        // Terminal mismatch: keep the next token.
        {"Missing assignment operator", "{x 5;}", {"Missing '=' before '5'. Action: Inserted '='"}},
        {"Missing semicolon", "{x=5 y=10;}", {"Missing ';' before 'y'. Action: Inserted ';'"}},

        // A synch entry pops E. An empty cell discards an input token.
        {"Missing expression", "{x=;}", {"Missing or invalid E before ';'. Action: Popped E to synchronize"},
         "P\n{ L }\n{ id = E ; L }\n"},
        {"Empty cell is not epsilon", "{x=+5;}", {"Unexpected token '+' while parsing E. Action: Discarded '+'"}},
        {"Discard then synchronize", "{x=+;}", {"Discarded '+' to retry E", "Popped E to synchronize"}},
        {"Discard unexpected operators", "{x=+*/5;}",
         {"Discarded '+'", "Discarded '*'", "Discarded '/'"}},
        {"Recover across multiple lines", "{x=;\ny 10;\nz=+7;\na=8;}",
         {"Missing or invalid E", "Line 2, column 3: Missing '='",
          "Line 3, column 3: Unexpected token '+'"}},

        {"Unexpected EOF", "{x=", {"end of input while parsing E. Action: Popped E",
                                   "Missing ';' before end of input. Action: Inserted ';'",
                                   "end of input while parsing L. Action: Popped L",
                                   "Missing '}' before end of input. Action: Inserted '}'"}},
        {"Trailing input", "{} x", {"Extra token 'x' after the program. Action: Discarded 'x'"}},
        {"Empty input requires a block", "", {"Missing or invalid P before end of input. Action: Popped P"}},
        {"Lexical error", "{x=@5;}", {"Unrecognized character. Action: Lexer discarded '@'"}},
        {"Previous lexical errors do not affect new input", "{x=5;}", {}}
    };

    int failures = 0;
    for (const TestCase& test : tests) {
        if (!runTest(parser, lexer, test)) {
            failures++;
        }
    }

    // Change the table for cases that need a different grammar or an invalid setup.
    setCell(table.cells["P"]["$"], {LAMBDA_STR});
    if (!runTest(parser, lexer, {"Nullable start symbol", "", {}, "P\n\\L\n"})) {
        failures++;
    }

    table.isLL1 = false;
    table.conflicts = {"Conflict at M[P, id]"};
    if (!runTest(parser, lexer, {"Reject conflicting table", "{}",
                                 {"not LL(1)", "Conflict at M[P, id]"}})) {
        failures++;
    }

    table.isLL1 = true;
    grammar.startSymbol = "Unknown";
    if (!runTest(parser, lexer, {"Reject invalid start symbol", "{}", {"Invalid start symbol"}})) {
        failures++;
    }

    cout << failures << " failed parser tests\n";
    return failures == 0 ? 0 : 1;
}
