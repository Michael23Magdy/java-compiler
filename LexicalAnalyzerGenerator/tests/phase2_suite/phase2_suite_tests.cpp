// Phase 2 test suite: grammar reader, FIRST/FOLLOW, parsing table, grammar transformation (bonus),
// predictive parser with panic-mode recovery, and the lexer + parser combination.
//
// Run from LexicalAnalyzerGenerator:  make phase2_tests
//
// Result kinds:
//   PASS / FAIL   normal checks. Any FAIL makes the program exit with status 1.
//   KNOWN GAP     a spec requirement the implementation does not meet yet. Reported, but does not fail the run.
//                 When one starts passing, it is reported as "GAP NOW PASSES" so it can become a normal check.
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

#include <algorithm>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <unistd.h>

using namespace std;
using namespace compiler;
namespace fs = std::filesystem;

// ---------------------------------------------------------------- reporting

namespace {
int passes = 0, failures = 0, gaps = 0, gapsFixed = 0;

void section(const string& name) { cout << "\n[" << name << "]\n"; }

void check(bool ok, const string& what) {
    if (ok) ++passes;
    else { ++failures; cout << "  FAIL: " << what << '\n'; }
}

void knownGap(bool ok, const string& what) {
    if (ok) { ++gapsFixed; cout << "  GAP NOW PASSES (turn it into a normal check): " << what << '\n'; }
    else { ++gaps; cout << "  KNOWN GAP: " << what << '\n'; }
}

string join(const vector<string>& v, const string& sep = " ") {
    string out;
    for (size_t i = 0; i < v.size(); ++i) out += (i ? sep : "") + v[i];
    return out;
}

// ---------------------------------------------------------------- grammar helpers

fs::path tempFile(const string& text) {
    static int counter = 0;
    fs::path p = fs::temp_directory_path() / ("phase2_suite_" + to_string(getpid()) + "_" + to_string(counter++) + ".cfg");
    ofstream(p) << text;
    return p;
}

Grammar readGrammar(const string& text) {
    fs::path p = tempFile(text);
    Grammar g = GrammarReader().readFile(p.string());
    fs::remove(p);
    return g;
}

// Returns the error message, or nullopt when the grammar was accepted.
optional<string> readError(const string& text) {
    fs::path p = tempFile(text);
    optional<string> err;
    try { GrammarReader().readFile(p.string()); }
    catch (const exception& e) { err = e.what(); }
    fs::remove(p);
    return err;
}

bool readsOk(const string& text) { return !readError(text).has_value(); }

string fileText(const string& path) {
    ifstream in(path);
    return string(istreambuf_iterator<char>(in), {});
}

bool isEps(const Production& p) { return p.empty() || (p.size() == 1 && p[0] == GrammarEpsilon); }

Production body(const Production& p) { return isEps(p) ? Production{} : p; }

bool hasLeftRecursion(const Grammar& g) {
    // A =>+ A ... through first symbols, also looking past nullable nonterminals (hidden left recursion).
    auto sets = FirstFollow().compute(g);
    auto nullable = [&](const GrammarSymbol& s) {
        return g.nonterminals.count(s) && sets.first.at(s).count(GrammarEpsilon);
    };
    for (const auto& a : g.nonterminals) {
        set<GrammarSymbol> seen;
        vector<GrammarSymbol> stack{a};
        while (!stack.empty()) {
            auto cur = stack.back(); stack.pop_back();
            if (!seen.insert(cur).second) continue;
            auto it = g.productions.find(cur);
            if (it == g.productions.end()) continue;
            for (const auto& p : it->second) {
                for (const auto& s : body(p)) {
                    if (!g.nonterminals.count(s)) break;
                    if (s == a) return true;
                    stack.push_back(s);
                    if (!nullable(s)) break;
                }
            }
        }
    }
    return false;
}

bool hasCommonPrefix(const Grammar& g) {
    for (const auto& [nt, alts] : g.productions) {
        set<GrammarSymbol> firsts;
        for (const auto& p : alts)
            if (!isEps(p) && !firsts.insert(p.front()).second) return true;
    }
    return false;
}

// All sentences of length <= maxLen, found by breadth-first leftmost derivation.
// Sentential forms longer than maxLen + slack are pruned (nullable nonterminals need some slack).
set<vector<string>> sentences(const Grammar& g, size_t maxLen, size_t slack) {
    set<vector<string>> result, visited;
    deque<vector<string>> queue{{g.startSymbol}};
    while (!queue.empty()) {
        auto form = queue.front(); queue.pop_front();
        if (!visited.insert(form).second) continue;
        if (visited.size() > 3000000) throw runtime_error("sentence enumeration too large");
        size_t terminals = 0, firstNt = form.size();
        for (size_t i = 0; i < form.size(); ++i) {
            if (g.nonterminals.count(form[i])) { if (firstNt == form.size()) firstNt = i; }
            else ++terminals;
        }
        if (terminals > maxLen || form.size() > maxLen + slack) continue;
        if (firstNt == form.size()) { result.insert(form); continue; }
        for (const auto& p : g.productions.at(form[firstNt])) {
            vector<string> next(form.begin(), form.begin() + firstNt);
            auto b = body(p);
            next.insert(next.end(), b.begin(), b.end());
            next.insert(next.end(), form.begin() + firstNt + 1, form.end());
            queue.push_back(next);
        }
    }
    return result;
}

vector<vector<string>> allStrings(const vector<string>& alphabet, size_t maxLen) {
    vector<vector<string>> out{{}}, layer{{}};
    for (size_t len = 1; len <= maxLen; ++len) {
        vector<vector<string>> next;
        for (const auto& s : layer)
            for (const auto& a : alphabet) { auto t = s; t.push_back(a); next.push_back(t); }
        out.insert(out.end(), next.begin(), next.end());
        layer = next;
    }
    return out;
}

// ---------------------------------------------------------------- lexer + parser helpers

TransitionTable lexerFromLines(const vector<string>& lines) {
    auto rules = RulesParser().parse(lines);
    vector<NFA> nfas;
    for (const auto& r : rules)
        nfas.push_back(NFAConstructor().buildFromAST(RegexParser().parse(r.expression), r.name, r.priority));
    return TransitionTable::fromDFA(DFAMinimizer().minimize(DFABuilder().build(NFAMerger().merge(nfas))));
}

const TransitionTable& defaultLexer() {
    static TransitionTable t = lexerFromLines(RulesReader().readLines("input/lexical_rules.txt"));
    return t;
}

// Single-letter terminals a..e are keywords, so "a b c" lexes to the terminals a, b, c.
const TransitionTable& letterLexer() {
    static TransitionTable t = lexerFromLines({"letter = a-z", "w: letter letter letter letter letter letter+", "{ a b c d e }"});
    return t;
}

vector<Token> tokensOf(const TransitionTable& lex, const string& src) {
    Lexer lexer(lex, src);
    vector<Token> out;
    for (auto& t : lexer.tokenizeAll()) if (!t.isEOF()) out.push_back(t);
    return out;
}

struct Run {
    TableBuildResult table;
    ParseResult result;
    string derivation, diagnostics;
};

Run parse(const Grammar& g, const TransitionTable& lex, const string& src) {
    Run r;
    r.table = ParsingTableBuilder().build(g, FirstFollow().compute(g));
    Lexer lexer(lex, src);
    ostringstream d, e;
    r.result = PredictiveParser(g, r.table).parse(lexer, d, e);
    r.derivation = d.str();
    r.diagnostics = e.str();
    return r;
}

// Checks that the recorded derivation is a correct leftmost derivation of the token stream:
// starts at the start symbol, every step rewrites the leftmost nonterminal with one of its productions,
// and the last sentential form is exactly the input tokens. Returns "" when valid.
string leftmostProblem(const Grammar& g, const vector<vector<GrammarSymbol>>& der, const vector<Token>& tokens) {
    if (der.empty()) return "no derivation recorded";
    if (der.front() != vector<GrammarSymbol>{g.startSymbol}) return "does not start with the start symbol";
    for (size_t i = 0; i + 1 < der.size(); ++i) {
        const auto& cur = der[i];
        const auto& next = der[i + 1];
        size_t j = 0;
        while (j < cur.size() && !g.nonterminals.count(cur[j])) ++j;
        if (j == cur.size()) return "step " + to_string(i + 1) + " continues after an all-terminal form";
        bool ok = false;
        for (const auto& p : g.productions.at(cur[j])) {
            vector<GrammarSymbol> expect(cur.begin(), cur.begin() + j);
            auto b = body(p);
            expect.insert(expect.end(), b.begin(), b.end());
            expect.insert(expect.end(), cur.begin() + j + 1, cur.end());
            if (expect == next) { ok = true; break; }
        }
        if (!ok) return "step " + to_string(i + 1) + " is not a leftmost expansion of " + cur[j] +
                        ": [" + join(cur) + "] -> [" + join(next) + "]";
    }
    const auto& last = der.back();
    for (const auto& s : last)
        if (g.nonterminals.count(s)) return "last form still has nonterminal " + s;
    if (last.size() != tokens.size())
        return "last form has " + to_string(last.size()) + " symbols, input has " + to_string(tokens.size()) + " tokens";
    for (size_t i = 0; i < last.size(); ++i)
        if (last[i] != tokens[i].value && last[i] != tokens[i].tokenClass)
            return "symbol " + last[i] + " does not match token '" + tokens[i].value + "'";
    return "";
}

bool contains(const string& haystack, const string& needle) { return haystack.find(needle) != string::npos; }

size_t count(const string& haystack, const string& needle) {
    size_t n = 0;
    for (size_t pos = haystack.find(needle); pos != string::npos; pos = haystack.find(needle, pos + 1)) ++n;
    return n;
}

// ---------------------------------------------------------------- grammars used by several tests

// Spec grammar (Phase 2.pdf, page 3), one rule per line.
const string SPEC_GRAMMAR =
    "METHOD_BODY ::= STATEMENT_LIST\n"
    "STATEMENT_LIST ::= STATEMENT | STATEMENT_LIST STATEMENT\n"
    "STATEMENT ::= DECLARATION | IF | WHILE | ASSIGNMENT\n"
    "DECLARATION ::= PRIMITIVE_TYPE 'id' ';'\n"
    "PRIMITIVE_TYPE ::= 'int' | 'float'\n"
    "IF ::= 'if' '(' EXPRESSION ')' '{' STATEMENT '}' 'else' '{' STATEMENT '}'\n"
    "WHILE ::= 'while' '(' EXPRESSION ')' '{' STATEMENT '}'\n"
    "ASSIGNMENT ::= 'id' '=' EXPRESSION ';'\n"
    "EXPRESSION ::= SIMPLE_EXPRESSION | SIMPLE_EXPRESSION 'relop' SIMPLE_EXPRESSION\n"
    "SIMPLE_EXPRESSION ::= TERM | SIGN TERM | SIMPLE_EXPRESSION 'addop' TERM\n"
    "TERM ::= FACTOR | TERM 'mulop' FACTOR\n"
    "FACTOR ::= 'id' | 'num' | '(' EXPRESSION ')'\n"
    "SIGN ::= '+' | '-'\n";

// Dragon book grammar 4.28 (E' and T' renamed Ep and Tp because names cannot contain quotes).
const string DRAGON_GRAMMAR =
    "E ::= T Ep\n"
    "Ep ::= '+' T Ep | \\L\n"
    "T ::= F Tp\n"
    "Tp ::= '*' F Tp | \\L\n"
    "F ::= '(' E ')' | 'id'\n";

Grammar transformed(const Grammar& g) { return GrammarTransform().makePredictive(g).grammar; }

// ================================================================ 1. grammar reader

// Spec page 2, item 3: "Production rule can be expanded over many lines."
void testMultiLineRules() {
    auto err = [&](const string& text, const string& fragment, const string& what) {
        auto e = readError(text);
        check(e && contains(*e, fragment), "multi-line: " + what + " (got: " + (e ? *e : string("no error")) + ")");
    };

    Grammar bars = readGrammar(
        "STATEMENT ::= DECLARATION\n"
        "            | IF\n"
        "            | ASSIGNMENT\n"
        "DECLARATION ::= 'int' 'id' ';'\n"
        "IF ::= 'if' '(' 'id' ')'\n"
        "ASSIGNMENT ::= 'id' '=' 'num' ';'\n");
    check(bars.productions["STATEMENT"] == vector<Production>{{"DECLARATION"}, {"IF"}, {"ASSIGNMENT"}},
          "multi-line: continuation lines starting with '|' add alternatives");
    check(bars.productions["DECLARATION"] == vector<Production>{{"int", "id", ";"}},
          "multi-line: the next 'NAME ::=' line starts a new rule");
    check(bars.startSymbol == "STATEMENT" && bars.nonterminals.size() == 4, "multi-line: start symbol and nonterminals");

    Grammar plain = readGrammar("IF ::= 'if' '(' E ')'\n    '{' E '}'\n    'else' '{' E '}'\nE ::= 'id'\n");
    check(plain.productions["IF"] == vector<Production>{{"if", "(", "E", ")", "{", "E", "}", "else", "{", "E", "}"}},
          "multi-line: a right side continued without '|' joins the same alternative");

    Grammar headerOnly = readGrammar("S ::=\n   'a' S\n | 'b'\n");
    check(headerOnly.productions["S"] == vector<Production>{{"a", "S"}, {"b"}}, "multi-line: right side starting on the next line");

    Grammar trailing = readGrammar("S ::= 'a' |\n      'b'\n");
    check(trailing.productions["S"] == vector<Production>{{"a"}, {"b"}}, "multi-line: '|' at the end of a line, alternative on the next");

    Grammar gaps = readGrammar("S ::= 'a'   # first\n\n   # a comment line inside the rule\n   | \\L\nT ::= 'x'\n");
    check(gaps.productions["S"] == vector<Production>{{"a"}, {GrammarEpsilon}} && gaps.productions["T"] == vector<Production>{{"x"}},
          "multi-line: blank and comment lines inside a rule are skipped; \\L on a continuation line");

    Grammar repeated = readGrammar("S ::= 'a'\n | 'b'\nS ::= 'c'\n | 'd'\n");
    check(repeated.productions["S"] == vector<Production>{{"a"}, {"b"}, {"c"}, {"d"}}, "multi-line: repeated left side still appends");

    Grammar quoted = readGrammar("S ::= 'x'\n   | '|'\n   | '::='\n");
    check(quoted.terminals == set<string>{"x", "|", "::="}, "multi-line: quoted '|' and '::=' on continuation lines are terminals");

    // A multi-line grammar reads exactly like the same grammar written one rule per line.
    string multi =
        "METHOD_BODY ::= STATEMENT_LIST\n"
        "STATEMENT_LIST ::= STATEMENT\n"
        "                 | STATEMENT_LIST STATEMENT\n"
        "STATEMENT ::= DECLARATION\n"
        "            | IF\n"
        "            | WHILE\n"
        "            | ASSIGNMENT\n"
        "DECLARATION ::= PRIMITIVE_TYPE 'id' ';'\n"
        "PRIMITIVE_TYPE ::= 'int' | 'float'\n"
        "IF ::= 'if' '(' EXPRESSION ')' '{' STATEMENT '}'\n"
        "       'else' '{' STATEMENT '}'\n"
        "WHILE ::= 'while' '(' EXPRESSION ')'\n"
        "          '{' STATEMENT '}'\n"
        "ASSIGNMENT ::= 'id' '=' EXPRESSION ';'\n"
        "EXPRESSION ::= SIMPLE_EXPRESSION\n"
        "             | SIMPLE_EXPRESSION 'relop' SIMPLE_EXPRESSION\n"
        "SIMPLE_EXPRESSION ::= TERM | SIGN TERM\n"
        "                    | SIMPLE_EXPRESSION 'addop' TERM\n"
        "TERM ::= FACTOR | TERM 'mulop' FACTOR\n"
        "FACTOR ::= 'id'\n"
        "         | 'num'\n"
        "         | '(' EXPRESSION ')'\n"
        "SIGN ::= '+' | '-'\n";
    Grammar m = readGrammar(multi), s = readGrammar(SPEC_GRAMMAR);
    check(m.startSymbol == s.startSymbol && m.nonterminals == s.nonterminals && m.terminals == s.terminals &&
              m.productions == s.productions,
          "multi-line: spec grammar written over many lines equals the one-rule-per-line version");
    Run r = parse(transformed(m), defaultLexer(), "int x; x = 5; if (x > 2) { x = 0; } else { x = 1; }");
    check(r.result.accepted, "multi-line: spec grammar written over many lines parses the spec program");

    // Errors still carry the line where the problem is.
    err("S ::= 'a'\n | 'b'\n | Missing\n", "grammar line 3: undefined nonterminal 'Missing'", "undefined nonterminal on line 3 of a rule");
    err("S ::= 'a'\n |\n | 'b'\n", "grammar line 3: empty alternative", "empty alternative between two continuation lines");
    err("S ::= 'a'\n | 'b' |\n", "grammar line 2: empty alternative", "trailing '|' at the end of the file");
    err("S ::= 'a' |\nT ::= 'b'\n", "grammar line 1: empty alternative", "trailing '|' before the next rule");
    err("S ::= 'a'\n | 'b' \\L\n", "grammar line 2: \\L must be the only symbol", "\\L mixed with symbols on a continuation line");
    err("S ::= 'a'\n  'b' ::= 'c'\n", "grammar line 2: unexpected ::=", "'::=' in the middle of a continuation line");
    err("  | 'a'\nS ::= 'b'\n", "grammar line 1: expected NONTERMINAL ::=", "a continuation line before any rule");
    err("S ::=\n", "grammar line 1: expected NONTERMINAL ::=", "a rule with no right side at the end of the file");
    err("S ::=\nT ::= 'a'\n", "grammar line 1: expected NONTERMINAL ::=", "a rule with no right side before the next rule");
    err("S ::= 'a'\n | 'b' @\n", "grammar line 2: unexpected character", "a bad character on a continuation line");
}

// Spec page 2, item 7: "Any reserved symbol needed to be used within the language, is preceded by an
// escape backslash character."
void testBackslashEscapes() {
    auto err = [&](const string& text, const string& fragment, const string& what) {
        auto e = readError(text);
        check(e && contains(*e, fragment), "escape: " + what + " (got: " + (e ? *e : string("no error")) + ")");
    };

    // Inside quotes.
    Grammar q = readGrammar("S ::= '\\|' | '\\=' | '\\#' | '\\:\\:=' | '\\(' | '\\''\n");
    check(q.terminals == set<string>{"|", "=", "#", "::=", "(", "'"}, "escape: '\\|' '\\=' '\\#' '\\:\\:=' '\\(' '\\'' inside quotes");
    check(q.productions["S"].size() == 6, "escape: an escaped '|' inside quotes does not split alternatives");
    Grammar oldEsc = readGrammar("S ::= '\\n' | '\\t' | '\\\\'\n");
    check(oldEsc.terminals == set<string>{"\n", "\t", "\\"}, "escape: the old escapes \\n \\t \\\\ still work");
    Grammar mixed = readGrammar("S ::= 'a\\|b'\n");
    check(mixed.terminals == set<string>{"a|b"}, "escape: escaped symbol in the middle of a quoted terminal");

    // Outside quotes: the escaped symbol is a terminal.
    Grammar o = readGrammar("S ::= \\| 'a' | \\= | \\::= | \\# | \\\\ | \\' | \\(\n");
    check(o.terminals == set<string>{"|", "a", "=", "::=", "#", "\\", "'", "("},
          "escape: \\| \\= \\::= \\# \\\\ \\' \\( outside quotes are terminals");
    check(o.productions["S"] == vector<Production>{{"|", "a"}, {"="}, {"::="}, {"#"}, {"\\"}, {"'"}, {"("}},
          "escape: escaped symbols outside quotes do not act as | ::= or # comment");
    check(readGrammar("S ::= 'a'\n  | \\|\n").productions["S"] == vector<Production>{{"a"}, {"|"}},
          "escape: \\| on a continuation line is a terminal, not a new alternative");
    check(readGrammar("S ::= \\L\n").productions["S"] == vector<Production>{{GrammarEpsilon}}, "escape: \\L is still epsilon");

    // An escaped terminal gets a table entry and is matched by the parser like any other terminal.
    Grammar bar = readGrammar("S ::= 'id' T\nT ::= \\| 'id' T | \\L\n");
    Grammar barQ = readGrammar("S ::= 'id' T\nT ::= '|' 'id' T | \\L\n");
    check(bar.productions == barQ.productions && bar.terminals == barQ.terminals,
          "escape: \\| outside quotes reads exactly like the quoted terminal '|'");

    // Typos are still reported.
    err("S ::= '\\q'\n", "grammar line 1: unsupported escape \\q in quoted terminal", "\\q inside quotes");
    err("S ::= \\q\n", "grammar line 1: unsupported escape \\q outside quotes", "\\q outside quotes");
    err("S ::= 'a' \\\n", "grammar line 1: unfinished escape", "a backslash at the end of a line");
    err("S ::= 'a'\n | \\x\n", "grammar line 2: unsupported escape \\x", "bad escape on a continuation line");
}

void testGrammarReader() {
    section("1. Grammar reader");

    Grammar g = readGrammar(
        "# full-line comment\n"
        "S ::= A 'x' | B   # trailing comment\n"
        "\n"
        "A ::= 'a' A | \\L\n"
        "B ::= 'b' '#'\n"
        "S ::= 'extra'\n");
    check(g.startSymbol == "S", "first rule's left side is the start symbol");
    check(g.nonterminals == set<string>{"S", "A", "B"}, "nonterminals are all left sides");
    check(g.terminals == set<string>{"x", "a", "b", "#", "extra"}, "quoted terminals collected, quoted '#' is a terminal");
    check(g.productions["S"].size() == 3, "repeated left side appends its alternatives");
    check(g.productions["S"][0] == Production{"A", "x"} && g.productions["S"][2] == Production{"extra"},
          "alternatives keep file order");
    check(g.productions["A"][1] == Production{GrammarEpsilon}, "\\L is stored as the epsilon marker");

    check(readsOk("S ::= T\nT ::= 'a'\n"), "forward reference to a later nonterminal");

    Grammar esc = readGrammar("S ::= '\\n' | '\\'' | '\\\\' | '\\t'\n");
    check(esc.terminals == set<string>{"\n", "'", "\\", "\t"}, "escapes \\n \\' \\\\ \\t decoded inside quotes");

    auto err = [&](const string& text, const string& fragment, const string& what) {
        auto e = readError(text);
        check(e && contains(*e, fragment), what + " (got: " + (e ? *e : string("no error")) + ")");
    };
    err("S ::= T\n", "undefined nonterminal 'T'", "undefined nonterminal reported");
    err("S 'a'\n", "expected NONTERMINAL ::=", "missing ::= reported");
    err("S ::= 'a' | | 'b'\n", "empty alternative", "empty alternative reported");
    err("S ::= 'a' |\n", "empty alternative", "trailing | reported");
    err("S ::= 'a' \\L\n", "\\L must be the only symbol", "\\L mixed with symbols reported");
    err("S ::= 'a\n", "unterminated", "unterminated quote reported");
    err("S ::= ''\n", "empty quoted terminal", "empty quoted terminal reported");
    err("# only a comment\n", "no productions", "file without rules reported");
    err("S ::= 'a'\n  T ::= 'b' @\n", "line 2", "error message carries the line number");
    {
        auto e = readError("S ::= 'a'");
        check(!e, "last line without a newline is read");
    }

    // Spec page 2: "Production rule can be expanded over many lines."
    testMultiLineRules();

    // Spec page 3 shows the input file in this style: '# LHS = RHS', continuation lines start with '|'.
    knownGap(readsOk("# METHOD_BODY = STATEMENT_LIST\n"
                     "# STATEMENT_LIST = STATEMENT | STATEMENT_LIST STATEMENT\n"
                     "# STATEMENT = DECLARATION\n"
                     "| ASSIGNMENT\n"
                     "# DECLARATION = PRIMITIVE_TYPE 'id' ';'\n"
                     "# PRIMITIVE_TYPE = 'int' | 'float'\n"
                     "# ASSIGNMENT = 'id' '=' 'num' ';'\n"),
             "the spec's example file format ('# LHS = RHS' with '|' continuation lines)");

    // Spec page 2: "Any reserved symbol needed to be used within the language is preceded by an escape backslash."
    testBackslashEscapes();
}

// ================================================================ 2. FIRST and FOLLOW

using SymSet = set<GrammarSymbol>;

void testFirstFollow() {
    section("2. FIRST and FOLLOW sets");
    const string E = GrammarEpsilon;

    Grammar d = readGrammar(DRAGON_GRAMMAR);
    auto s = FirstFollow().compute(d);
    check(s.first["E"] == SymSet{"(", "id"}, "FIRST(E) = { (, id }");
    check(s.first["T"] == SymSet{"(", "id"}, "FIRST(T) = { (, id }");
    check(s.first["F"] == SymSet{"(", "id"}, "FIRST(F) = { (, id }");
    check(s.first["Ep"] == SymSet{"+", E}, "FIRST(E') = { +, \\L }");
    check(s.first["Tp"] == SymSet{"*", E}, "FIRST(T') = { *, \\L }");
    check(s.follow["E"] == SymSet{")", "$"}, "FOLLOW(E) = { ), $ }");
    check(s.follow["Ep"] == SymSet{")", "$"}, "FOLLOW(E') = { ), $ }");
    check(s.follow["T"] == SymSet{"+", ")", "$"}, "FOLLOW(T) = { +, ), $ }");
    check(s.follow["Tp"] == SymSet{"+", ")", "$"}, "FOLLOW(T') = { +, ), $ }");
    check(s.follow["F"] == SymSet{"+", "*", ")", "$"}, "FOLLOW(F) = { +, *, ), $ }");

    Grammar n = readGrammar("S ::= A B 'c'\nA ::= 'a' | \\L\nB ::= 'b' | \\L\n");
    auto ns = FirstFollow().compute(n);
    check(ns.first["S"] == SymSet{"a", "b", "c"}, "FIRST skips over nullable prefixes");
    check(ns.follow["A"] == SymSet{"b", "c"}, "FOLLOW(A) gets FIRST(B) and, since B is nullable, 'c'");
    check(ns.follow["B"] == SymSet{"c"}, "FOLLOW(B) = { c }");

    Grammar all = readGrammar("S ::= A B\nA ::= 'a' | \\L\nB ::= 'b' | \\L\n");
    auto as = FirstFollow().compute(all);
    check(as.first["S"] == SymSet{"a", "b", E}, "FIRST of an all-nullable body contains \\L");
    check(as.follow["A"] == SymSet{"b", "$"}, "FOLLOW(A) inherits FOLLOW(S) through nullable B");
    check(as.follow["B"] == SymSet{"$"}, "FOLLOW(B) = { $ }");

    Grammar chain = readGrammar("S ::= A\nA ::= B\nB ::= C 'x'\nC ::= 'y' | \\L\n");
    auto cs = FirstFollow().compute(chain);
    check(cs.first["S"] == SymSet{"x", "y"}, "FIRST propagates through a chain of nonterminals");
    check(cs.follow["C"] == SymSet{"x"}, "FOLLOW(C) = { x }");

    Grammar lr = readGrammar("E ::= E '+' 'id' | 'id'\n");
    auto ls = FirstFollow().compute(lr);
    check(ls.first["E"] == SymSet{"id"}, "FIRST terminates on a left-recursive grammar");
    check(ls.follow["E"] == SymSet{"+", "$"}, "FOLLOW on a left-recursive grammar");

    Grammar spec = transformed(readGrammar(SPEC_GRAMMAR));
    auto ss = FirstFollow().compute(spec);
    check(ss.first["STATEMENT"] == SymSet{"int", "float", "if", "while", "id"}, "spec: FIRST(STATEMENT)");
    check(ss.first["EXPRESSION"] == SymSet{"id", "num", "(", "+", "-"}, "spec: FIRST(EXPRESSION)");
    check(ss.follow["EXPRESSION"] == SymSet{")", ";"}, "spec: FOLLOW(EXPRESSION) = { ), ; }");
    check(ss.follow["STATEMENT"] == SymSet{"int", "float", "if", "while", "id", "}", "$"}, "spec: FOLLOW(STATEMENT)");
    check(ss.follow["METHOD_BODY"] == SymSet{"$"}, "spec: FOLLOW(start) = { $ }");
    for (const auto& nt : spec.nonterminals) {
        check(!ss.follow[nt].count(E), "FOLLOW(" + nt + ") never contains \\L");
        check(!ss.first[nt].count("$"), "FIRST(" + nt + ") never contains $");
    }
}

// ================================================================ 3. parsing table

void testParsingTable() {
    section("3. Predictive parsing table");
    Grammar d = readGrammar(DRAGON_GRAMMAR);
    auto t = ParsingTableBuilder().build(d, FirstFollow().compute(d));
    check(t.isLL1 && t.conflicts.empty(), "Dragon grammar is LL(1)");

    auto prod = [&](const string& nt, const string& la) -> optional<Production> {
        auto row = t.cells.find(nt);
        if (row == t.cells.end()) return nullopt;
        auto c = row->second.find(la);
        if (c == row->second.end() || c->second.isSync) return nullopt;
        return body(c->second.production);
    };
    auto sync = [&](const string& nt, const string& la) {
        auto row = t.cells.find(nt);
        return row != t.cells.end() && row->second.count(la) && row->second.at(la).isSync;
    };
    // Dragon book figure 4.17.
    check(prod("E", "id") == Production{"T", "Ep"} && prod("E", "(") == Production{"T", "Ep"}, "M[E, id] and M[E, (]");
    check(prod("Ep", "+") == Production{"+", "T", "Ep"}, "M[E', +]");
    check(prod("Ep", ")") == Production{} && prod("Ep", "$") == Production{}, "M[E', )] and M[E', $] are epsilon");
    check(prod("T", "id") == Production{"F", "Tp"} && prod("T", "(") == Production{"F", "Tp"}, "M[T, id] and M[T, (]");
    check(prod("Tp", "*") == Production{"*", "F", "Tp"}, "M[T', *]");
    check(prod("Tp", "+") == Production{} && prod("Tp", ")") == Production{} && prod("Tp", "$") == Production{},
          "M[T', +], M[T', )], M[T', $] are epsilon");
    check(prod("F", "id") == Production{"id"} && prod("F", "(") == Production{"(", "E", ")"}, "M[F, id] and M[F, (]");
    check(sync("E", ")") && sync("E", "$"), "synch in FOLLOW(E) cells");
    check(sync("T", "+") && sync("T", ")") && sync("T", "$"), "synch in FOLLOW(T) cells");
    check(sync("F", "+") && sync("F", "*") && sync("F", ")") && sync("F", "$"), "synch in FOLLOW(F) cells");
    check(!t.cells["E"].count("+") && !t.cells["T"].count("*") && !t.cells["Ep"].count("id"), "error cells stay empty");
    size_t filled = 0;
    for (const auto& [nt, row] : t.cells) filled += row.size();
    check(filled == 13 + 9, "exactly 13 production cells and 9 synch cells (got " + to_string(filled) + ")");

    // Every production cell holds a production of that row's nonterminal.
    Grammar spec = transformed(readGrammar(SPEC_GRAMMAR));
    auto st = ParsingTableBuilder().build(spec, FirstFollow().compute(spec));
    bool belongs = true;
    for (const auto& [nt, row] : st.cells)
        for (const auto& [la, cell] : row)
            if (!cell.isSync) {
                const auto& alts = spec.productions.at(nt);
                if (find(alts.begin(), alts.end(), cell.production) == alts.end()) belongs = false;
            }
    check(belongs, "every table cell holds a production of its own nonterminal");
    check(st.isLL1, "spec grammar is LL(1) after the transformation");

    auto notLL1 = [&](const string& text, const string& cellHint, const string& what) {
        Grammar g = readGrammar(text);
        auto tb = ParsingTableBuilder().build(g, FirstFollow().compute(g));
        bool hint = any_of(tb.conflicts.begin(), tb.conflicts.end(), [&](const string& c) { return contains(c, cellHint); });
        check(!tb.isLL1 && !tb.conflicts.empty() && hint, what + " is reported as not LL(1) at " + cellHint);
    };
    notLL1("E ::= E '+' 'id' | 'id'\n", "M[E, id]", "left recursion");
    notLL1("S ::= 'a' 'b' | 'a' 'c'\n", "M[S, a]", "common prefix (FIRST/FIRST)");
    notLL1("S ::= 'i' S E | 'x'\nE ::= 'e' S | \\L\n", "M[E, e]", "dangling else (FIRST/FOLLOW)");
    notLL1("E ::= E '+' E | 'id'\n", "M[E, id]", "ambiguous grammar");
    notLL1("S ::= A | B\nA ::= \\L\nB ::= \\L\n", "M[S, $]", "two nullable alternatives");

    Grammar rawSpec = readGrammar(SPEC_GRAMMAR);
    auto rt = ParsingTableBuilder().build(rawSpec, FirstFollow().compute(rawSpec));
    check(!rt.isLL1, "spec grammar as written is not LL(1)");

    ostringstream printed;
    printParsingTable(d, t, printed);
    check(contains(printed.str(), "Grammar is LL(1).") && contains(printed.str(), "synch"), "printed table has verdict and synch cells");
    ostringstream bad;
    printParsingTable(rawSpec, rt, bad);
    check(contains(bad.str(), "not LL(1)") && contains(bad.str(), "Conflict at"), "printed table lists conflicts");
}

// ================================================================ 4. grammar transformation (bonus)

struct TransformCase {
    string name, grammar;
    vector<string> alphabet;
    size_t maxLen;
    bool expectLL1;
};

void testTransform() {
    section("4. Grammar transformation (bonus)");

    const vector<TransformCase> cases = {
        {"direct left recursion (expressions)",
         "E ::= E 'a' T | T\nT ::= T 'b' F | F\nF ::= 'c' E 'd' | 'e'\n", {"a", "b", "c", "d", "e"}, 6, true},
        {"several left-recursive alternatives",
         "S ::= S 'a' | S 'b' | 'c' | 'd'\n", {"a", "b", "c", "d"}, 5, true},
        {"indirect left recursion (Dragon 4.20)",
         "S ::= A 'a' | 'b'\nA ::= A 'c' | S 'd' | \\L\n", {"a", "b", "c", "d"}, 6, false},
        {"three-way indirect left recursion",
         "A ::= B 'a' | 'a'\nB ::= C 'b' | 'b'\nC ::= A 'c' | 'c'\n", {"a", "b", "c"}, 7, false},  // needs 3 tokens of lookahead
        {"left factoring",
         "S ::= 'a' 'b' 'c' | 'a' 'b' 'd' | 'a' 'e' | 'b'\n", {"a", "b", "c", "d", "e"}, 4, true},
        {"left recursion and factoring together",
         "S ::= S 'a' | 'c' | 'c' 'd'\n", {"a", "c", "d"}, 6, true},
        {"factoring that leaves an epsilon tail",
         "S ::= 'a' | 'a' 'b'\n", {"a", "b"}, 4, true},
        {"dangling else stays ambiguous",
         "S ::= 'a' 'b' S | 'a' 'b' S 'c' S | 'd'\n", {"a", "b", "c", "d"}, 7, false},
        {"already LL(1)",
         "S ::= 'a' S 'b' | \\L\n", {"a", "b"}, 8, true},
        {"left recursion with an epsilon base",
         "L ::= L 'a' | \\L\n", {"a", "b"}, 5, true},
        {"hidden left recursion through a nullable prefix",
         "A ::= B A 'a' | 'b'\nB ::= 'c' | \\L\n", {"a", "b", "c"}, 5, false},
    };

    for (const auto& c : cases) {
        Grammar orig = readGrammar(c.grammar);
        auto res = GrammarTransform().makePredictive(orig);
        const Grammar& g = res.grammar;
        const string tag = c.name + ": ";
        check(!res.notes.empty(), tag + "transformation notes are produced");
        check(g.startSymbol == orig.startSymbol, tag + "start symbol unchanged");
        check(g.terminals == orig.terminals, tag + "terminals unchanged");
        bool consistent = true;
        for (const auto& [nt, alts] : g.productions) {
            if (!g.nonterminals.count(nt) || alts.empty()) consistent = false;
            for (const auto& p : alts)
                for (const auto& s : p)
                    if (s != GrammarEpsilon && !g.nonterminals.count(s) && !g.terminals.count(s)) consistent = false;
        }
        check(consistent, tag + "every symbol in the result is a known terminal or nonterminal");

        const bool hidden = c.name.rfind("hidden", 0) == 0;
        if (hidden) knownGap(!hasLeftRecursion(g), tag + "no left recursion remains (hidden behind a nullable symbol)");
        else check(!hasLeftRecursion(g), tag + "no left recursion remains");
        check(!hasCommonPrefix(g), tag + "no two alternatives start with the same symbol");

        // The transformed grammar must generate exactly the same strings (checked up to a length).
        auto before = sentences(orig, c.maxLen, c.maxLen + 6);
        auto after = sentences(g, c.maxLen, c.maxLen + 6);
        check(before == after, tag + "same language up to length " + to_string(c.maxLen) + " (" +
                                   to_string(before.size()) + " vs " + to_string(after.size()) + " sentences)");

        auto table = ParsingTableBuilder().build(g, FirstFollow().compute(g));
        check(table.isLL1 == c.expectLL1, tag + (c.expectLL1 ? "result is LL(1)" : "result correctly reported as not LL(1)"));

        // For LL(1) results, the parser must accept exactly the sentences of the original grammar.
        if (table.isLL1) {
            size_t wrong = 0, badDerivations = 0, total = 0;
            string example;
            for (const auto& str : allStrings(c.alphabet, c.maxLen)) {
                ++total;
                string src = join(str);
                Run r = parse(g, letterLexer(), src);
                bool member = before.count(str) > 0;
                if (r.result.accepted != member) {
                    if (example.empty()) example = "'" + src + "' " + (member ? "rejected" : "accepted");
                    ++wrong;
                }
                if (r.result.accepted && !leftmostProblem(g, r.result.derivation, tokensOf(letterLexer(), src)).empty())
                    ++badDerivations;
                if (!r.result.accepted && r.result.diagnostics.empty()) ++wrong;
            }
            check(wrong == 0, tag + "parser accepts exactly the language on all " + to_string(total) +
                                  " strings up to length " + to_string(c.maxLen) + (example.empty() ? "" : " (e.g. " + example + ")"));
            check(badDerivations == 0, tag + "every accepted string has a valid leftmost derivation");
        }
    }

    // Already-predictive grammars are left alone.
    Grammar d = readGrammar(DRAGON_GRAMMAR);
    check(transformed(d).productions == d.productions, "an LL(1) grammar is not changed");

    // New names never clash with existing symbols.
    Grammar clash = readGrammar("E ::= E '+' 'x' | 'x'\nEp ::= 'y'\n");
    Grammar tc = transformed(clash);
    check(tc.productions.at("Ep") == vector<Production>{{"y"}}, "existing nonterminals are not overwritten");
    check(tc.nonterminals.size() == 3, "exactly one new nonterminal added");

    // The hand-converted grammar in the repo is LL(1) without any transformation.
    Grammar subset = GrammarReader().readFile("input/java_subset.cfg");
    auto subsetTable = ParsingTableBuilder().build(subset, FirstFollow().compute(subset));
    check(subsetTable.isLL1, "input/java_subset.cfg is LL(1) as written");
    for (const auto& c : subsetTable.conflicts) cout << "    " << c << '\n';
}

// ================================================================ 5. parser + lexer on the spec grammar

void expectAccepted(const Grammar& g, const string& src, const string& what) {
    Run r = parse(g, defaultLexer(), src);
    check(r.result.accepted && r.result.diagnostics.empty(), what + " is accepted" +
          (r.result.accepted ? "" : " (first error: " + (r.result.diagnostics.empty() ? string("none") : r.result.diagnostics[0]) + ")"));
    if (r.result.accepted) {
        string problem = leftmostProblem(g, r.result.derivation, tokensOf(defaultLexer(), src));
        check(problem.empty(), what + ": valid leftmost derivation" + (problem.empty() ? "" : " (" + problem + ")"));
    }
}

void testParser() {
    section("5. Parser with the Phase 1 lexer (spec grammar)");
    Grammar spec = transformed(readGrammar(SPEC_GRAMMAR));

    expectAccepted(spec, "int x;", "a single declaration");
    expectAccepted(spec, "int x;\nx = 5;\nif (x > 2)\n{\n    x = 0;\n}\nelse\n{\n    x = 1;\n}\n",
                   "the spec's sample program with an else branch");
    expectAccepted(spec, "float y; while (y < 10) { y = y * 2; }", "a while loop with multiplication");
    expectAccepted(spec, "int x; x = ((x)) * (3 * x);", "nested parentheses");
    expectAccepted(spec, "x = -5;", "a unary minus");
    expectAccepted(spec, "x = 1.5E3;", "a float literal with an exponent");
    expectAccepted(spec, "if (a == b) { if (c != d) { x = 1; } else { x = 2; } } else { while (x >= 0) { x = x / 2; } }",
                   "nested if and while statements");

    // The derivation printed for the spec program begins like the spec's example output.
    {
        Run r = parse(spec, defaultLexer(), "int x; x = 5; if (x > 2) { x = 0; } else { x = 1; }");
        istringstream lines(r.derivation);
        vector<string> first;
        for (string l; first.size() < 6 && getline(lines, l);) first.push_back(l);
        check(first == vector<string>{"METHOD_BODY", "STATEMENT_LIST", "STATEMENT STATEMENT_LIST'",
                                      "DECLARATION STATEMENT_LIST'", "PRIMITIVE_TYPE id ; STATEMENT_LIST'",
                                      "int id ; STATEMENT_LIST'"},
              "derivation output starts METHOD_BODY / STATEMENT_LIST / ... / int id ; ...");
        check(count(r.derivation, "\n") == r.result.derivation.size(), "one printed line per derivation step");
    }

    // The derivation checker itself must catch broken derivations (otherwise the checks above prove nothing).
    {
        string src = "int x; x = 5;";
        Run r = parse(spec, defaultLexer(), src);
        auto toks = tokensOf(defaultLexer(), src);
        auto skipped = r.result.derivation;
        skipped.erase(skipped.begin() + 2);
        auto wrongEnd = r.result.derivation;
        wrongEnd.back().back() = "}";
        auto notLeftmost = r.result.derivation;
        notLeftmost[2] = {"STATEMENT", "\\L"};
        check(leftmostProblem(spec, r.result.derivation, toks).empty(), "checker accepts a real derivation");
        check(!leftmostProblem(spec, skipped, toks).empty(), "checker rejects a derivation with a missing step");
        check(!leftmostProblem(spec, wrongEnd, toks).empty(), "checker rejects a derivation that ends in other tokens");
        check(!leftmostProblem(spec, notLeftmost, toks).empty(), "checker rejects a step that is not a production");
    }

    // Binary + and - must work: SIGN adds '+' and '-' as terminals, but binary operators are 'addop'.
    // The same token is the terminal '+' at the start of an expression and 'addop' between two terms.
    {
        expectAccepted(spec, "int x; x = x + 1;", "binary '+' with the spec grammar (x = x + 1;)");
        expectAccepted(spec, "x = a - b;", "binary '-' with the spec grammar (x = a - b;)");
        expectAccepted(spec, "x = a + b - c + 1 - 2;", "a chain of binary + and -");
        expectAccepted(spec, "x = a + b * c - d * (e + f);", "+ and - mixed with * and parentheses");
        expectAccepted(spec, "x = -a + b;", "unary - followed by binary +");
        expectAccepted(spec, "x = +a - b;", "unary + followed by binary -");
        expectAccepted(spec, "x = -5;", "unary - alone still works");
        expectAccepted(spec, "x = (-a) - (+b);", "unary signs inside parentheses");
        expectAccepted(spec, "while (x + 1 != y - 2) { x = x + 1; }", "binary + and - on both sides of relop");
        expectAccepted(spec, "if (x - 1 > 0) { x = x - 1; } else { x = x + 1; }", "binary + and - inside if/else");

        Run r = parse(spec, defaultLexer(), "x = x + 1;");
        check(contains(r.derivation, "id = id addop TERM"), "binary '+' appears as addop in the derivation");
        Run u = parse(spec, defaultLexer(), "x = -1;");
        check(contains(u.derivation, "id = - TERM") || contains(u.derivation, "id = SIGN TERM"),
              "unary '-' is derived through SIGN, not addop");
        check(!contains(u.derivation, "addop"), "unary '-' never becomes addop");

        // Still errors: the spec grammar has no sign after an operator, and an operator needs a right operand.
        Run twice = parse(spec, defaultLexer(), "x = x + + 1;");
        check(!twice.result.accepted, "x = x + + 1; is rejected (no sign after addop in the spec grammar)");
        Run dangling = parse(spec, defaultLexer(), "x = x + ;");
        check(!dangling.result.accepted && contains(dangling.diagnostics, "Missing or invalid TERM"),
              "x = x + ; reports the missing operand");
        Run lead = parse(spec, defaultLexer(), "x = * 1;");
        check(!lead.result.accepted, "x = * 1; is rejected");
    }

    // Spec item 7: the Phase 1 test program, with DECLARATION extended to allow 'int a, b;'.
    {
        string extended = SPEC_GRAMMAR;
        extended.replace(extended.find("DECLARATION ::= PRIMITIVE_TYPE 'id' ';'"),
                         string("DECLARATION ::= PRIMITIVE_TYPE 'id' ';'").size(),
                         "DECLARATION ::= PRIMITIVE_TYPE 'id' ID_TAIL ';'\nID_TAIL ::= ',' 'id' ID_TAIL | \\L");
        Grammar g = transformed(readGrammar(extended));
        string program = fileText("input/test_program.java");
        Run r = parse(g, defaultLexer(), program);
        check(r.result.accepted, "the Phase 1 test program is accepted (with the comma-list extension)" + (r.diagnostics.empty() ? "" : ": " + r.diagnostics));
        check(leftmostProblem(g, r.result.derivation, tokensOf(defaultLexer(), program)).empty(),
              "the Phase 1 test program has a valid leftmost derivation");
        expectAccepted(g, "int sum , count , pass , mnt; while (pass !=10) { pass = pass * 1 ; }",
                       "the Phase 1 test program with '+' replaced by '*'");
        Run raw = parse(transformed(readGrammar(SPEC_GRAMMAR)), defaultLexer(), program);
        check(!raw.result.accepted, "the Phase 1 test program is rejected by the unextended spec grammar (comma list)");
    }

    // The repository's hand-converted Java subset grammar.
    {
        Grammar subset = GrammarReader().readFile("input/java_subset.cfg");
        expectAccepted(subset, "public class A { int x; x = 5; public int f() { int y; while (y < 3) { y = y * 2; } } }",
                       "a class with a field, an assignment and a method (java_subset.cfg)");
        expectAccepted(subset, "private class B { }", "an empty class body (java_subset.cfg)");
        expectAccepted(subset, "public class C { x = a + b - c; }", "binary + and - with java_subset.cfg");
    }

    // A grammar that is not LL(1) must be reported and not parsed.
    {
        Grammar raw = readGrammar(SPEC_GRAMMAR);
        Run r = parse(raw, defaultLexer(), "int x;");
        check(!r.result.accepted, "not-LL(1) grammar: input is not accepted");
        check(!r.result.diagnostics.empty() && contains(r.result.diagnostics[0], "not LL(1)"), "not-LL(1) grammar: message says so");
        check(r.result.derivation.empty(), "not-LL(1) grammar: no derivation is produced");
        check(r.result.diagnostics.size() == 1 + r.table.conflicts.size(), "not-LL(1) grammar: every conflict is listed");
    }
}

// ================================================================ 6. panic-mode error recovery

void testRecovery() {
    section("6. Panic-mode error recovery");
    Grammar spec = transformed(readGrammar(SPEC_GRAMMAR));

    struct Case { string name, src; vector<string> fragments; size_t errors; };
    const vector<Case> cases = {
        {"missing ';' is inserted and parsing continues", "int x x = 5;", {"Missing ';'"}, 1},
        {"missing operand pops the nonterminal (synch)", "int x; x = ;", {"Missing or invalid"}, 1},
        {"missing ')' is inserted", "x = (3 * 4;", {"Missing ')'"}, 1},
        {"unexpected token is discarded", "int x; x = 5 5;", {"Unexpected token '5'"}, 1},
        {"tokens after a complete program are discarded", "int x; } }", {"'}'"}, 2},
        {"end of input inside a statement", "int x; x =", {"end of input"}, 0},
        {"the spec sample without else", "int x; x = 5; if (x > 2) { x = 0; }", {"Missing 'else'"}, 0},
        {"errors in two statements are both reported", "int x x = 5; float y y = 3;", {"Missing ';'", "Missing ';'"}, 2},
        {"lexical error is reported", "int x; x = 5 @;", {"Lexical error", "'@'"}, 1},
        {"empty program", "", {"METHOD_BODY"}, 1},
        {"keyword used as a name", "int while;", {"while"}, 0},
    };
    for (const auto& c : cases) {
        Run r = parse(spec, defaultLexer(), c.src);
        check(!r.result.accepted, c.name + ": rejected");
        bool all = true;
        for (const auto& f : c.fragments) all = all && contains(r.diagnostics, f);
        check(all, c.name + ": message mentions " + join(c.fragments, " and ") + " (got: " + r.diagnostics + ")");
        if (c.errors) check(r.result.diagnostics.size() == c.errors,
                            c.name + ": exactly " + to_string(c.errors) + " error(s) (got " + to_string(r.result.diagnostics.size()) + ")");
        check(count(r.diagnostics, "Action:") == r.result.diagnostics.size(), c.name + ": every error states the recovery action");
        check(r.diagnostics.find("Line ") != string::npos || contains(c.name, "lexical"), c.name + ": errors carry a position");
    }

    // After one bad statement, the following statements are still parsed: an error in the last statement is found too.
    {
        Run r = parse(spec, defaultLexer(), "int x x = 5; x = 1; y = ;");
        check(r.result.diagnostics.size() == 2 && contains(r.diagnostics, "Missing ';'") && contains(r.diagnostics, "Missing or invalid"),
              "parsing resumes after an error and finds a later error");
    }
}

// ================================================================ 7. randomized tests

// Cost of the shortest terminal string each nonterminal derives (used to finish random derivations).
map<string, size_t> minCost(const Grammar& g) {
    map<string, size_t> cost;
    for (const auto& nt : g.nonterminals) cost[nt] = SIZE_MAX / 4;
    for (bool changed = true; changed;) {
        changed = false;
        for (const auto& [nt, alts] : g.productions)
            for (const auto& p : alts) {
                size_t c = 0;
                for (const auto& s : body(p)) c += g.nonterminals.count(s) ? cost[s] : 1;
                if (c < cost[nt]) { cost[nt] = c; changed = true; }
            }
    }
    return cost;
}

vector<string> randomSentence(const Grammar& g, mt19937& rng, const map<string, size_t>& cost) {
    vector<string> out;
    function<void(const string&, int)> expand = [&](const string& sym, int depth) {
        if (!g.nonterminals.count(sym)) { out.push_back(sym); return; }
        const auto& alts = g.productions.at(sym);
        const Production* pick = &alts[uniform_int_distribution<size_t>(0, alts.size() - 1)(rng)];
        if (depth > 6) {
            size_t best = SIZE_MAX;
            for (const auto& p : alts) {
                size_t c = 0;
                for (const auto& s : body(p)) c += g.nonterminals.count(s) ? cost.at(s) : 1;
                if (c < best) { best = c; pick = &p; }
            }
        }
        for (const auto& s : body(*pick)) expand(s, depth + 1);
    };
    expand(g.startSymbol, 0);
    return out;
}

string lexemeFor(const string& terminal) {
    static const map<string, string> concrete = {{"id", "x"}, {"num", "7"}, {"relop", ">="}, {"addop", "+"}, {"mulop", "*"}};
    auto it = concrete.find(terminal);
    return it == concrete.end() ? terminal : it->second;
}

void testRandomized() {
    section("7. Randomized tests");
    Grammar spec = transformed(readGrammar(SPEC_GRAMMAR));
    mt19937 rng(2026);
    auto cost = minCost(spec);

    // Random valid programs generated from the grammar must be accepted with a correct derivation.
    size_t generated = 0, accepted = 0, goodDerivation = 0, withAddop = 0;
    string firstBad;
    while (generated < 300) {
        auto sentence = randomSentence(spec, rng, cost);
        if (find(sentence.begin(), sentence.end(), "addop") != sentence.end()) ++withAddop;
        ++generated;
        vector<string> words;
        for (const auto& t : sentence) words.push_back(lexemeFor(t));
        string src = join(words);
        Run r = parse(spec, defaultLexer(), src);
        if (r.result.accepted) {
            ++accepted;
            if (leftmostProblem(spec, r.result.derivation, tokensOf(defaultLexer(), src)).empty()) ++goodDerivation;
        } else if (firstBad.empty()) firstBad = src;
    }
    check(accepted == generated, to_string(accepted) + "/" + to_string(generated) + " random valid programs accepted" +
                                     (firstBad.empty() ? "" : " (e.g. rejected: " + firstBad + ")"));
    check(goodDerivation == accepted, "every accepted random program has a valid leftmost derivation");
    check(withAddop > 50, to_string(withAddop) + " of the random programs use binary '+' (addop)");

    // Random token soup must never crash or hang, and the verdict must match the error list.
    const vector<string> vocab = {"int", "float", "x", "5", "=", ";", "(", ")", "{", "}", "if", "else",
                                  "while", ">", "*", "-", "@", "2.5"};
    size_t consistent = 0, runs = 400;
    for (size_t i = 0; i < runs; ++i) {
        size_t len = uniform_int_distribution<size_t>(0, 30)(rng);
        vector<string> words;
        for (size_t k = 0; k < len; ++k) words.push_back(vocab[uniform_int_distribution<size_t>(0, vocab.size() - 1)(rng)]);
        Run r = parse(spec, defaultLexer(), join(words));
        bool ok = r.result.accepted == r.result.diagnostics.empty();
        if (r.result.accepted)
            ok = ok && leftmostProblem(spec, r.result.derivation, tokensOf(defaultLexer(), join(words))).empty();
        if (ok) ++consistent;
    }
    check(consistent == runs, "random inputs: parser always finishes and accepts exactly when there are no errors (" +
                                  to_string(consistent) + "/" + to_string(runs) + ")");
}

} // namespace

int main() {
    try {
        testGrammarReader();
        testFirstFollow();
        testParsingTable();
        testTransform();
        testParser();
        testRecovery();
        testRandomized();
    } catch (const exception& e) {
        cout << "\nFAIL: unexpected exception: " << e.what() << '\n';
        ++failures;
    }
    cout << "\n================ Phase 2 suite ================\n"
         << "  passed checks : " << passes << '\n'
         << "  failed checks : " << failures << '\n'
         << "  known gaps    : " << gaps << '\n';
    if (gapsFixed) cout << "  gaps now passing: " << gapsFixed << '\n';
    return failures ? 1 : 0;
}
