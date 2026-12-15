#include <cassert>
#include <iostream>
#include <set>
#include "parser/GrammarTransform.h"

using namespace compiler;

namespace {

Grammar makeGrammar(const std::string& start,
                    const std::map<GrammarSymbol, std::vector<Production>>& rules,
                    const std::set<GrammarSymbol>& terminals) {
    Grammar g;
    g.startSymbol = start;
    g.productions = rules;
    g.terminals = terminals;
    for (const auto& entry : rules) g.nonterminals.insert(entry.first);
    return g;
}

bool leftRecursive(const Grammar& g) {
    for (const auto& entry : g.productions) {
        std::set<GrammarSymbol> seen;
        std::vector<GrammarSymbol> stack{entry.first};
        while (!stack.empty()) {
            GrammarSymbol cur = stack.back();
            stack.pop_back();
            if (!seen.insert(cur).second) continue;
            auto it = g.productions.find(cur);
            if (it == g.productions.end()) continue;
            for (const auto& p : it->second) {
                if (p.empty() || p.front() == "\\L") continue;
                if (p.front() == entry.first) return true;
                stack.push_back(p.front());
            }
        }
    }
    return false;
}

bool hasCommonPrefix(const Grammar& g) {
    for (const auto& entry : g.productions) {
        std::set<GrammarSymbol> firsts;
        for (const auto& p : entry.second) {
            if (!firsts.insert(p.front()).second) return true;
        }
    }
    return false;
}

void testExpressionGrammar() {
    std::cout << "[Test] Immediate left recursion (expression grammar)...\n";
    Grammar g = makeGrammar("E", {
        {"E", {{"E", "+", "T"}, {"T"}}},
        {"T", {{"T", "*", "F"}, {"F"}}},
        {"F", {{"(", "E", ")"}, {"id"}}},
    }, {"+", "*", "(", ")", "id"});
    Grammar out = GrammarTransform().makePredictive(g).grammar;

    assert((out.productions["E"] == std::vector<Production>{{"T", "E'"}}));
    assert((out.productions["E'"] == std::vector<Production>{{"+", "T", "E'"}, {"\\L"}}));
    assert((out.productions["T"] == std::vector<Production>{{"F", "T'"}}));
    assert((out.productions["T'"] == std::vector<Production>{{"*", "F", "T'"}, {"\\L"}}));
    assert(out.nonterminals.count("E'") && out.nonterminals.count("T'"));
    assert(!leftRecursive(out));
    std::cout << "  -> passed.\n";
}

void testIndirectLeftRecursion() {
    std::cout << "[Test] Indirect left recursion (S -> A a | b, A -> A c | S d | e)...\n";
    Grammar g = makeGrammar("S", {
        {"S", {{"A", "a"}, {"b"}}},
        {"A", {{"A", "c"}, {"S", "d"}, {"\\L"}}},
    }, {"a", "b", "c", "d"});
    Grammar out = GrammarTransform().makePredictive(g).grammar;

    assert((out.productions["S"] == std::vector<Production>{{"A", "a"}, {"b"}}));
    assert((out.productions["A"] == std::vector<Production>{{"b", "d", "A'"}, {"A'"}}));
    assert((out.productions["A'"] == std::vector<Production>{{"c", "A'"}, {"a", "d", "A'"}, {"\\L"}}));
    assert(!leftRecursive(out));
    std::cout << "  -> passed.\n";
}

void testLeftFactoring() {
    std::cout << "[Test] Left factoring (dangling else)...\n";
    Grammar g = makeGrammar("S", {
        {"S", {{"i", "E", "t", "S"}, {"i", "E", "t", "S", "e", "S"}, {"a"}}},
        {"E", {{"b"}}},
    }, {"i", "t", "e", "a", "b"});
    Grammar out = GrammarTransform().makePredictive(g).grammar;

    assert((out.productions["S"] == std::vector<Production>{{"i", "E", "t", "S", "S'"}, {"a"}}));
    assert((out.productions["S'"] == std::vector<Production>{{"\\L"}, {"e", "S"}}));
    std::cout << "  -> passed.\n";
}

void testNestedFactoring() {
    std::cout << "[Test] Repeated left factoring...\n";
    Grammar g = makeGrammar("A", {
        {"A", {{"a", "b", "c"}, {"a", "b", "d"}, {"a", "e"}, {"f"}}},
    }, {"a", "b", "c", "d", "e", "f"});
    Grammar out = GrammarTransform().makePredictive(g).grammar;

    assert((out.productions["A"] == std::vector<Production>{{"a", "A'"}, {"f"}}));
    assert((out.productions["A'"] == std::vector<Production>{{"b", "A''"}, {"e"}}));
    assert((out.productions["A''"] == std::vector<Production>{{"c"}, {"d"}}));
    assert(!hasCommonPrefix(out));
    std::cout << "  -> passed.\n";
}

void testSpecGrammar() {
    std::cout << "[Test] Left recursive grammar from the Phase 2 spec...\n";
    Grammar g = makeGrammar("METHOD_BODY", {
        {"METHOD_BODY", {{"STATEMENT_LIST"}}},
        {"STATEMENT_LIST", {{"STATEMENT"}, {"STATEMENT_LIST", "STATEMENT"}}},
        {"STATEMENT", {{"DECLARATION"}, {"IF"}, {"WHILE"}, {"ASSIGNMENT"}}},
        {"DECLARATION", {{"PRIMITIVE_TYPE", "id", ";"}}},
        {"PRIMITIVE_TYPE", {{"int"}, {"float"}}},
        {"IF", {{"if", "(", "EXPRESSION", ")", "{", "STATEMENT", "}", "else", "{", "STATEMENT", "}"}}},
        {"WHILE", {{"while", "(", "EXPRESSION", ")", "{", "STATEMENT", "}"}}},
        {"ASSIGNMENT", {{"id", "=", "EXPRESSION", ";"}}},
        {"EXPRESSION", {{"SIMPLE_EXPRESSION"}, {"SIMPLE_EXPRESSION", "relop", "SIMPLE_EXPRESSION"}}},
        {"SIMPLE_EXPRESSION", {{"TERM"}, {"SIGN", "TERM"}, {"SIMPLE_EXPRESSION", "addop", "TERM"}}},
        {"TERM", {{"FACTOR"}, {"TERM", "mulop", "FACTOR"}}},
        {"FACTOR", {{"id"}, {"num"}, {"(", "EXPRESSION", ")"}}},
        {"SIGN", {{"+"}, {"-"}}},
    }, {"id", ";", "int", "float", "if", "(", ")", "{", "}", "else", "while", "=",
        "relop", "addop", "mulop", "num", "+", "-"});
    GrammarTransformResult result = GrammarTransform().makePredictive(g);
    const Grammar& out = result.grammar;

    assert(!leftRecursive(out));
    assert(!hasCommonPrefix(out));
    assert((out.productions.at("STATEMENT_LIST") == std::vector<Production>{{"STATEMENT", "STATEMENT_LIST'"}}));
    assert((out.productions.at("EXPRESSION") == std::vector<Production>{{"SIMPLE_EXPRESSION", "EXPRESSION'"}}));
    assert((out.productions.at("EXPRESSION'") == std::vector<Production>{{"\\L"}, {"relop", "SIMPLE_EXPRESSION"}}));
    for (const auto& note : result.notes) std::cout << "    " << note << "\n";
    std::cout << "  -> passed.\n";
}

void testAlreadyPredictive() {
    std::cout << "[Test] LL(1) grammar is left unchanged...\n";
    Grammar g = makeGrammar("EXPRESSION", {
        {"EXPRESSION", {{"SIMPLE_EXPRESSION", "EXPRESSION_TAIL"}}},
        {"EXPRESSION_TAIL", {{"relop", "SIMPLE_EXPRESSION"}, {"\\L"}}},
        {"SIMPLE_EXPRESSION", {{"id"}, {"num"}}},
    }, {"relop", "id", "num"});
    GrammarTransformResult result = GrammarTransform().makePredictive(g);
    assert(result.grammar.productions == g.productions);
    assert(result.grammar.nonterminals == g.nonterminals);
    assert(result.notes.size() == 1);
    std::cout << "  -> passed.\n";
}

void testFreshNamesAvoidClashes() {
    std::cout << "[Test] Fresh names skip existing symbols...\n";
    Grammar g = makeGrammar("E", {
        {"E", {{"E", "+", "id"}, {"id"}}},
        {"E'", {{"x"}}},
    }, {"+", "id", "x"});
    Grammar out = GrammarTransform().makePredictive(g).grammar;
    assert((out.productions["E"] == std::vector<Production>{{"id", "E''"}}));
    assert((out.productions["E'"] == std::vector<Production>{{"x"}}));
    std::cout << "  -> passed.\n";
}

}

int main() {
    testExpressionGrammar();
    testIndirectLeftRecursion();
    testLeftFactoring();
    testNestedFactoring();
    testSpecGrammar();
    testAlreadyPredictive();
    testFreshNamesAvoidClashes();
    std::cout << "All grammar transform tests passed.\n";
    return 0;
}
