// From the repository root: make -C LexicalAnalyzerGenerator run_phase2
#include "parser/GrammarReader.h"
#include "parser/GrammarTransform.h"
#include "parser/Parser.h"
#include "input/RulesReader.h"
#include "input/RulesParser.h"
#include "regex/RegexParser.h"
#include "automata/NFAConstructor.h"
#include "automata/NFAMerger.h"
#include "automata/DFABuilder.h"
#include "automata/DFAMinimizer.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

using namespace std;
using namespace compiler;
namespace fs = std::filesystem;

TransitionTable buildLexer(const fs::path& path) {
    // Read the Phase 1 token rules.
    auto rules = RulesParser().parse(RulesReader().readLines(path.string()));
    if (rules.empty()) throw runtime_error("No lexer rules found in " + path.string());

    // Build one NFA for each rule.
    vector<NFA> nfas;
    for (const auto& rule : rules) {
        auto tree = RegexParser().parse(rule.expression);
        nfas.push_back(NFAConstructor().buildFromAST(tree, rule.name, rule.priority));
    }

    // Combine the NFAs into one DFA and minimize it.
    auto dfa = DFABuilder().build(NFAMerger().merge(nfas));
    return TransitionTable::fromDFA(DFAMinimizer().minimize(dfa));
}

int main(int argc, char** argv) try {
    if (argc != 1 && argc != 3 && argc != 4) {
        cerr << "Usage: run_parser [grammar.cfg input.txt [lexical_rules.txt]]\n";
        return 2;
    }

    // [Step 1] Use the default paths or the ones you provide.
    fs::path bin = fs::canonical(argv[0]).parent_path();
    fs::path project = bin.parent_path();
    fs::path grammarPath = project / "tests/phase2/grammar.cfg";
    fs::path inputPath = project / "tests/phase2/input.txt";
    fs::path rulesPath = project / "input/lexical_rules.txt";
    fs::path output = bin / "phase2_results";
    if (argc >= 3) {
        grammarPath = argv[1];
        inputPath = argv[2];
    }
    if (argc == 4) rulesPath = argv[3];

    cout << "Grammar: " << grammarPath << "\nInput: " << inputPath << "\nRules: " << rulesPath << '\n';

    // [Step 2] Read the grammar rules.
    auto original = GrammarReader().readFile(grammarPath.string());

    // [Step 3] Remove left recursion and apply left factoring.
    auto grammar = GrammarTransform().makePredictive(original).grammar;

    // [Step 4] Find the FIRST and FOLLOW sets.
    auto sets = FirstFollow().compute(grammar);

    // [Step 5] Build the parsing table and check for conflicts.
    auto table = ParsingTableBuilder().build(grammar, sets);

    // [Step 6] Read the input program.
    ifstream input(inputPath);
    if (!input) throw runtime_error("Cannot open " + inputPath.string());
    string source(istreambuf_iterator<char>(input), {});

    // [Step 7] Set up the lexer to give the parser one token at a time.
    Lexer lexer(buildLexer(rulesPath), source);

    // [Step 8] Open the output files and save the table.
    fs::create_directories(output);
    ofstream tableFile(output / "table.txt");
    ofstream derivation(output / "derivation.txt");
    ofstream diagnostics(output / "diagnostics.txt");
    if (!tableFile || !derivation || !diagnostics) throw runtime_error("Cannot write results");
    printParsingTable(grammar, table, tableFile);

    // [Step 9] Parse the input and record the derivation and errors.
    auto result = PredictiveParser(grammar, table).parse(lexer, derivation, diagnostics);

    // [Step 10] Close the files and check for write errors.
    tableFile.close();
    derivation.close();
    diagnostics.close();
    if (!tableFile || !derivation || !diagnostics) throw runtime_error("Could not finish writing results");

    // [Step 11] Show the result and any errors.
    cout << (table.isLL1 ? "LL(1)" : "Not LL(1)") << " after grammar transformation\n";
    cout << (result.accepted ? "ACCEPTED" : "REJECTED") << '\n';
    for (const auto& message : result.diagnostics) cout << message << '\n';
    cout << "Results in " << output << '\n';
    return result.accepted ? 0 : 1;
} catch (const exception& error) {
    cerr << "Run failed: " << error.what() << '\n';
    return 2;
}
