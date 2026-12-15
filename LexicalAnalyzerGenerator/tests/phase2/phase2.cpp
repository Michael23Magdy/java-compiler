// Phase 2 command-line tool: runs the whole parser-generator pipeline, or one part of it.
// Normally started through run_phase2.sh in the repository root, which builds it and shows a menu.
//
//   phase2 COMMAND [--no-transform] [-g grammar.cfg] [-i program.txt] [-r lexical_rules.txt] [-o output_dir]
//
// Commands:
//   full          whole pipeline (grammar -> transform -> FIRST/FOLLOW -> table -> lexer -> parse)
//   transform     grammar transformation alone: original grammar, steps, transformed grammar, LL(1) check
//   grammar       the grammar as read from the file
//   first-follow  FIRST and FOLLOW sets
//   table         predictive parsing table and LL(1) check
//   tokens        Phase 1 lexer token stream for the program
//   parse         leftmost derivation and panic-mode error recovery
//
// --no-transform uses the grammar exactly as written (no left-recursion removal / left factoring).
// All inputs are files. Defaults: phase2_input/ in the repository root. Results: phase2_output/.
// Exit status: 0 success / accepted, 1 not LL(1) or program rejected, 2 usage or file error.
#include "parser/GrammarReader.h"
#include "parser/GrammarTransform.h"
#include "parser/FirstFollow.h"
#include "parser/ParsingTable.h"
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
#include <sstream>
#include <stdexcept>

using namespace std;
using namespace compiler;
namespace fs = std::filesystem;

namespace {

struct Options {
    string command = "full";
    fs::path grammarPath, programPath, rulesPath, outputDir;
    bool transform = true;
};

const char* USAGE =
    "Usage: ./run_phase2.sh                 (menu)\n"
    "       ./run_phase2.sh COMMAND [options]\n"
    "\n"
    "Main commands\n"
    "  full                 whole pipeline WITH grammar transformation\n"
    "  full-no-transform    whole pipeline WITHOUT grammar transformation\n"
    "  transform            grammar transformation alone, with its result\n"
    "\n"
    "Single steps\n"
    "  grammar              grammar as read from the file\n"
    "  first-follow         FIRST and FOLLOW sets\n"
    "  table                predictive parsing table and LL(1) check\n"
    "  tokens               Phase 1 lexer token stream for the program\n"
    "  parse                leftmost derivation and error recovery\n"
    "\n"
    "Options\n"
    "  --no-transform       use the grammar exactly as written\n"
    "  -g FILE              grammar file        (default: phase2_input/grammar.cfg)\n"
    "  -i FILE              program file        (default: phase2_input/program.txt)\n"
    "  -r FILE              lexical rules file  (default: phase2_input/lexical_rules.txt)\n"
    "  -o DIR               results folder      (default: phase2_output)\n"
    "  -h                   show this help\n";

// ---------- formatting helpers ----------

string showSymbol(const Grammar& g, const GrammarSymbol& s) {
    if (s == GrammarEpsilon) return "\\L";
    if (s == GrammarEndMarker) return "$";
    if (g.nonterminals.count(s)) return s;
    string out = "'";
    for (char c : s) {
        if (c == '\n') out += "\\n";
        else if (c == '\t') out += "\\t";
        else if (c == '\r') out += "\\r";
        else if (c == '\'') out += "\\'";
        else if (c == '\\') out += "\\\\";
        else out += c;
    }
    return out + "'";
}

string showProduction(const Grammar& g, const Production& p) {
    if (p.empty()) return "\\L";
    string out;
    for (const auto& s : p) out += (out.empty() ? "" : " ") + showSymbol(g, s);
    return out;
}

string showSet(const Grammar& g, const set<GrammarSymbol>& symbols) {
    string out = "{ ";
    bool first = true;
    for (const auto& s : symbols) {
        out += (first ? "" : ", ") + showSymbol(g, s);
        first = false;
    }
    return out + (first ? "}" : " }");
}

// Start symbol first, then the remaining nonterminals.
vector<GrammarSymbol> nonterminalOrder(const Grammar& g) {
    vector<GrammarSymbol> order{g.startSymbol};
    for (const auto& nt : g.nonterminals)
        if (nt != g.startSymbol) order.push_back(nt);
    return order;
}

void printGrammar(const Grammar& g, ostream& out) {
    out << "Start symbol : " << g.startSymbol << '\n';
    out << "Nonterminals (" << g.nonterminals.size() << "): ";
    for (const auto& nt : nonterminalOrder(g)) out << nt << ' ';
    out << "\nTerminals    (" << g.terminals.size() << "): ";
    for (const auto& t : g.terminals) out << showSymbol(g, t) << ' ';
    out << "\n\nProductions:\n";
    for (const auto& nt : nonterminalOrder(g)) {
        auto it = g.productions.find(nt);
        if (it == g.productions.end()) continue;
        out << "  " << nt << " ::=";
        for (size_t i = 0; i < it->second.size(); ++i)
            out << (i ? " | " : " ") << showProduction(g, it->second[i]);
        out << '\n';
    }
}

void printFirstFollow(const Grammar& g, const FirstFollowSets& sets, ostream& out) {
    size_t width = 0;
    for (const auto& nt : g.nonterminals) width = max(width, nt.size());
    out << "FIRST sets:\n";
    for (const auto& nt : nonterminalOrder(g)) {
        string label = "FIRST(" + nt + ")";
        out << "  " << label << string(width + 8 - label.size(), ' ') << "= " << showSet(g, sets.first.at(nt)) << '\n';
    }
    out << "\nFOLLOW sets:\n";
    for (const auto& nt : nonterminalOrder(g)) {
        string label = "FOLLOW(" + nt + ")";
        out << "  " << label << string(width + 9 - label.size(), ' ') << "= " << showSet(g, sets.follow.at(nt)) << '\n';
    }
}

void printConflicts(const TableBuildResult& table, ostream& out) {
    out << (table.isLL1 ? "Grammar is LL(1)." : "Grammar is NOT LL(1). Conflicts:") << '\n';
    for (const auto& conflict : table.conflicts) out << "  - " << conflict << '\n';
}

// One line per filled cell: easier to read in a terminal than the wide grid.
void printTableEntries(const Grammar& g, const TableBuildResult& table, ostream& out) {
    out << "Parsing table entries (M[nonterminal, lookahead] = action):\n";
    for (const auto& nt : nonterminalOrder(g)) {
        auto row = table.cells.find(nt);
        if (row == table.cells.end()) continue;
        for (const auto& [lookahead, cell] : row->second) {
            out << "  M[" << nt << ", " << showSymbol(g, lookahead) << "] = ";
            if (cell.isSync) out << "synch\n";
            else out << nt << " -> " << showProduction(g, cell.production) << '\n';
        }
    }
    out << '\n';
    printConflicts(table, out);
}

TableBuildResult buildTable(const Grammar& g) {
    return ParsingTableBuilder().build(g, FirstFollow().compute(g));
}

// ---------- pipeline pieces ----------

TransitionTable buildLexerTable(const fs::path& path) {
    auto rules = RulesParser().parse(RulesReader().readLines(path.string()));
    if (rules.empty()) throw runtime_error("no lexer rules found in " + path.string());
    vector<NFA> nfas;
    for (const auto& rule : rules)
        nfas.push_back(NFAConstructor().buildFromAST(RegexParser().parse(rule.expression), rule.name, rule.priority));
    auto dfa = DFABuilder().build(NFAMerger().merge(nfas));
    return TransitionTable::fromDFA(DFAMinimizer().minimize(dfa));
}

string readProgram(const Options& opt) {
    ifstream in(opt.programPath);
    if (!in) throw runtime_error("cannot open program file: " + opt.programPath.string());
    return string(istreambuf_iterator<char>(in), {});
}

void printTokens(const TransitionTable& lexerTable, const string& source, ostream& out) {
    Lexer lexer(lexerTable, source);
    out << "  line:col  class     lexeme\n";
    for (const auto& token : lexer.tokenizeAll()) {
        if (token.isEOF()) break;
        string pos = to_string(token.line) + ":" + to_string(token.column);
        out << "  " << pos << string(pos.size() < 10 ? 10 - pos.size() : 1, ' ')
            << token.tokenClass << string(token.tokenClass.size() < 10 ? 10 - token.tokenClass.size() : 1, ' ')
            << token.value << '\n';
    }
    out << "  (end of input: $)\n";
    if (lexer.getErrorHandler().hasErrors()) {
        out << "\nLexical errors:\n";
        for (const auto& e : lexer.getErrorHandler().getErrors())
            out << "  line " << e.line << ", column " << e.column << ": " << e.message << '\n';
    }
}

// Every section goes to the console and to its own file in the results folder.
class Report {
public:
    explicit Report(fs::path dir) : dir_(std::move(dir)) { fs::create_directories(dir_); }

    void section(const string& title, const string& file, const string& text) {
        cout << "\n==================== " << title << " ====================\n" << text;
        ofstream f(dir_ / file);
        if (!f) throw runtime_error("cannot write " + (dir_ / file).string());
        f << text;
        saved_.push_back(file);
    }
    void saveOnly(const string& file, const string& text) {
        ofstream f(dir_ / file);
        if (!f) throw runtime_error("cannot write " + (dir_ / file).string());
        f << text;
        saved_.push_back(file);
    }
    void footer() const {
        cout << "\nSaved in " << dir_.string() << "/ :";
        for (const auto& f : saved_) cout << ' ' << f;
        cout << '\n';
    }

private:
    fs::path dir_;
    vector<string> saved_;
};

template <typename F>
string capture(F&& print) {
    ostringstream s;
    print(s);
    return s.str();
}

Options parseArgs(int argc, char** argv) {
    Options opt;
    fs::path repo = fs::canonical(argv[0]).parent_path().parent_path().parent_path();
    opt.grammarPath = repo / "phase2_input/grammar.cfg";
    opt.programPath = repo / "phase2_input/program.txt";
    opt.rulesPath = repo / "phase2_input/lexical_rules.txt";
    opt.outputDir = repo / "phase2_output";

    const set<string> commands = {"full", "transform", "grammar", "first-follow", "table", "tokens", "parse"};
    for (int i = 1; i < argc; ++i) {
        string a = argv[i];
        auto value = [&]() -> string {
            if (i + 1 >= argc) throw invalid_argument("option " + a + " needs a file name");
            return argv[++i];
        };
        if (a == "-h" || a == "--help" || a == "help") { cout << USAGE; exit(0); }
        else if (a == "-g") opt.grammarPath = value();
        else if (a == "-i") opt.programPath = value();
        else if (a == "-r") opt.rulesPath = value();
        else if (a == "-o") opt.outputDir = value();
        else if (a == "--no-transform") opt.transform = false;
        else if (a == "full-no-transform") { opt.command = "full"; opt.transform = false; }
        else if (commands.count(a)) opt.command = a;
        else throw invalid_argument("unknown command or option '" + a + "'");
    }
    return opt;
}

int run(const Options& opt) {
    const string& cmd = opt.command;
    const bool full = cmd == "full";
    const bool usesProgram = full || cmd == "tokens" || cmd == "parse";
    const bool usesGrammar = cmd != "tokens";

    // Remove the previous run's results (only files this tool writes) so nothing stale is left behind.
    for (const char* name : {"1_grammar.txt", "1_original_grammar.txt", "2_transform_steps.txt",
                             "2_transformed_grammar.txt", "3_transformed_grammar.txt", "3_first_follow.txt",
                             "4_parsing_table.txt", "4_parsing_table_grid.txt", "5_tokens.txt", "tokens.txt",
                             "6_derivation.txt", "7_errors.txt"})
        fs::remove(opt.outputDir / name);

    string title = full ? (opt.transform ? "Whole pipeline WITH grammar transformation"
                                         : "Whole pipeline WITHOUT grammar transformation")
                 : cmd == "transform" ? "Grammar transformation" : "Step: " + cmd;
    if (!full && cmd != "transform" && cmd != "grammar" && cmd != "tokens")
        title += opt.transform ? " (with grammar transformation)" : " (without grammar transformation)";
    cout << "#### " << title << " ####\n";
    if (usesGrammar) cout << "Grammar file : " << opt.grammarPath.string() << '\n';
    if (usesProgram) cout << "Program file : " << opt.programPath.string() << '\n';
    if (usesProgram) cout << "Lexer rules  : " << opt.rulesPath.string() << '\n';

    // Check every needed file before doing any work.
    auto requireFile = [](const fs::path& p, const string& what) {
        if (!fs::is_regular_file(p)) throw runtime_error(what + " file not found: " + p.string());
    };
    if (usesGrammar) requireFile(opt.grammarPath, "grammar");
    if (usesProgram) requireFile(opt.programPath, "program");
    if (usesProgram) requireFile(opt.rulesPath, "lexical rules");

    Report report(opt.outputDir);

    if (cmd == "tokens") {
        string text = capture([&](ostream& o) { printTokens(buildLexerTable(opt.rulesPath), readProgram(opt), o); });
        report.section("Phase 1 lexer: token stream", "tokens.txt", text);
        report.footer();
        return 0;
    }

    // [1] Read the grammar.
    Grammar original = GrammarReader().readFile(opt.grammarPath.string());
    if (cmd == "grammar" || full) {
        report.section("1. Grammar as read", "1_grammar.txt", capture([&](ostream& o) { printGrammar(original, o); }));
        if (!full) { report.footer(); return 0; }
    }

    // [2] Bonus: remove left recursion, then left factor.
    if (cmd == "transform") {
        auto result = GrammarTransform().makePredictive(original);
        report.section("Original grammar", "1_original_grammar.txt",
                       capture([&](ostream& o) { printGrammar(original, o); o << '\n'; printConflicts(buildTable(original), o); }));
        report.section("Transformation steps", "2_transform_steps.txt", capture([&](ostream& o) {
            for (size_t i = 0; i < result.notes.size(); ++i) o << "  " << i + 1 << ". " << result.notes[i] << '\n';
        }));
        TableBuildResult after = buildTable(result.grammar);
        report.section("Transformed grammar", "3_transformed_grammar.txt",
                       capture([&](ostream& o) { printGrammar(result.grammar, o); o << '\n'; printConflicts(after, o); }));
        report.footer();
        return after.isLL1 ? 0 : 1;
    }

    Grammar grammar = original;
    if (opt.transform) {
        auto result = GrammarTransform().makePredictive(original);
        grammar = result.grammar;
        if (full)
            report.section("2. Grammar transformation (left recursion + left factoring)", "2_transformed_grammar.txt",
                           capture([&](ostream& o) {
                               o << "Steps:\n";
                               for (size_t i = 0; i < result.notes.size(); ++i)
                                   o << "  " << i + 1 << ". " << result.notes[i] << '\n';
                               o << "\nTransformed grammar:\n";
                               printGrammar(grammar, o);
                           }));
    } else if (full) {
        report.section("2. Grammar transformation", "2_transformed_grammar.txt",
                       "Skipped: the grammar is used exactly as written.\n");
    }

    // [3] FIRST and FOLLOW.
    FirstFollowSets sets = FirstFollow().compute(grammar);
    if (cmd == "first-follow" || full) {
        report.section(full ? "3. FIRST and FOLLOW sets" : "FIRST and FOLLOW sets", "3_first_follow.txt",
                       capture([&](ostream& o) { printFirstFollow(grammar, sets, o); }));
        if (!full) { report.footer(); return 0; }
    }

    // [4] Predictive parsing table.
    TableBuildResult table = ParsingTableBuilder().build(grammar, sets);
    if (cmd == "table" || full) {
        report.section(full ? "4. Predictive parsing table" : "Predictive parsing table", "4_parsing_table.txt",
                       capture([&](ostream& o) { printTableEntries(grammar, table, o); }));
        report.saveOnly("4_parsing_table_grid.txt", capture([&](ostream& o) { printParsingTable(grammar, table, o); }));
        if (!full) { report.footer(); return table.isLL1 ? 0 : 1; }
    }

    // [5] Phase 1 lexer, then [6] parser pulling tokens from it.
    string source = readProgram(opt);
    TransitionTable lexerTable = buildLexerTable(opt.rulesPath);
    if (full)
        report.section("5. Phase 1 lexer: token stream", "5_tokens.txt",
                       capture([&](ostream& o) { printTokens(lexerTable, source, o); }));

    Lexer lexer(lexerTable, source);
    ostringstream derivation, diagnostics;
    ParseResult result = PredictiveParser(grammar, table).parse(lexer, derivation, diagnostics);
    report.section(full ? "6. Leftmost derivation" : "Leftmost derivation", "6_derivation.txt",
                   derivation.str().empty() ? "(none: parsing did not start)\n" : derivation.str());
    report.section(full ? "7. Errors and panic-mode recovery" : "Errors and panic-mode recovery", "7_errors.txt",
                   diagnostics.str().empty() ? "(none)\n" : diagnostics.str());

    cout << "\nRESULT: " << (result.accepted ? "ACCEPTED" : "REJECTED") << '\n';
    report.footer();
    return result.accepted ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    try {
        return run(parseArgs(argc, argv));
    } catch (const invalid_argument& e) {
        cerr << "Error: " << e.what() << "\n\n" << USAGE;
        return 2;
    } catch (const exception& e) {
        cerr << "\nError: " << e.what() << '\n';
        return 2;
    }
}
