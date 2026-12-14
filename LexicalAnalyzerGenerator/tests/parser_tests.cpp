// From LexicalAnalyzerGenerator, compile and run with:
// g++ -std=c++17 -Iinclude tests/parser_tests.cpp src/parser/Parser.cpp src/{input,regex,automata,generator,lexer}/*.cpp -o /tmp/parser_tests
// /tmp/parser_tests
#include "parser/Parser.h"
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

// Small grammar for testing Parser.cpp independently of the table builder.
// P -> { L }
// L -> id = E ; L | epsilon
// E -> num | id
TableBuildResult buildParsingTable() {
    TableBuildResult table;
    table.cells["P"]["{"] = {"{", "L", "}"};
    table.cells["L"]["id"] = {"id", "=", "E", ";", "L"};
    table.cells["L"]["}"] = {"\\L"};
    table.cells["E"]["num"] = {"num"};
    table.cells["E"]["id"] = {"id"};

    // FOLLOW(P) contains $ and FOLLOW(E) contains the semicolon.
    table.cells["P"]["$"] = {"synch"};
    table.cells["E"][";"] = {"synch"};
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
        {"Missing assignment operator", "{x 5;}", {"Missing '=' before '5'"}},
        {"Missing semicolon", "{x=5 y=10;}", {"Missing ';' before 'y'"}},

        // A synch entry pops E. An empty cell discards an input token.
        {"Missing expression", "{x=;}", {"Missing or invalid E before ';'"},
         "P\n{ L }\n{ id = E ; L }\n"},
        {"Discard unexpected operators", "{x=+*/5;}",
         {"Unexpected token '+'", "Unexpected token '*'", "Unexpected token '/'"}},
        {"Recover across multiple lines", "{x=;\ny 10;\nz=+7;\na=8;}",
         {"Missing or invalid E", "Line 2, column 3: Missing '='",
          "Line 3, column 3: Unexpected token '+'"}},

        {"Unexpected EOF", "{x=", {"end of input while parsing E", "Missing ';'",
                                   "end of input while parsing L", "Missing '}'"}},
        {"Trailing input", "{} x", {"Extra token 'x'"}},
        {"Empty input requires a block", "", {"Missing or invalid P"}},
        {"Lexical error", "{x=@5;}", {"Lexical error at line 1, column 4"}},
        {"Previous lexical errors do not affect new input", "{x=5;}", {}}
    };

    int failures = 0;
    for (const TestCase& test : tests) {
        if (!runTest(parser, lexer, test)) {
            failures++;
        }
    }

    // Change the table for cases that need a different grammar or an invalid setup.
    table.cells["P"]["$"] = {};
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
