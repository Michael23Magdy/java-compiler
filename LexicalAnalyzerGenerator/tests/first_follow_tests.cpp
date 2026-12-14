#include "parser/FirstFollow.h"

#include <cassert>
#include <iostream>
#include <set>
#include <string>

using namespace compiler;

namespace {

const GrammarSymbol EPSILON = "\\L";
const GrammarSymbol EOF_SYMBOL = "$";

void expectSet(const std::map<GrammarSymbol, std::set<GrammarSymbol>>& sets,
               const GrammarSymbol& symbol,
               const std::set<GrammarSymbol>& expected) {
    const auto it = sets.find(symbol);
    assert(it != sets.end());
    assert(it->second == expected);
}

void testNullableSequenceAndFollowPropagation() {
    // S -> A B
    // A -> a | epsilon
    // B -> b | epsilon
    Grammar grammar;
    grammar.startSymbol = "S";
    grammar.nonterminals = {"S", "A", "B"};
    grammar.terminals = {"a", "b"};
    grammar.productions = {
        {"S", {{"A", "B"}}},
        {"A", {{"a"}, {EPSILON}}},
        {"B", {{"b"}, {EPSILON}}}
    };

    const FirstFollowSets sets = FirstFollow().compute(grammar);

    expectSet(sets.first, "A", {"a", EPSILON});
    expectSet(sets.first, "B", {"b", EPSILON});
    expectSet(sets.first, "S", {"a", "b", EPSILON});

    expectSet(sets.follow, "S", {EOF_SYMBOL});
    expectSet(sets.follow, "A", {"b", EOF_SYMBOL});
    expectSet(sets.follow, "B", {EOF_SYMBOL});
}

void testNullablePrefixBeforeTerminal() {
    // S -> A b
    // A -> a | epsilon
    Grammar grammar;
    grammar.startSymbol = "S";
    grammar.nonterminals = {"S", "A"};
    grammar.terminals = {"a", "b"};
    grammar.productions = {
        {"S", {{"A", "b"}}},
        {"A", {{"a"}, {EPSILON}}}
    };

    const FirstFollowSets sets = FirstFollow().compute(grammar);

    expectSet(sets.first, "S", {"a", "b"});
    expectSet(sets.first, "A", {"a", EPSILON});
    expectSet(sets.follow, "S", {EOF_SYMBOL});
    expectSet(sets.follow, "A", {"b"});
}

void testDirectLeftRecursion() {
    // E -> E + T | T
    // T -> id
    Grammar grammar;
    grammar.startSymbol = "E";
    grammar.nonterminals = {"E", "T"};
    grammar.terminals = {"+", "id"};
    grammar.productions = {
        {"E", {{"E", "+", "T"}, {"T"}}},
        {"T", {{"id"}}}
    };

    const FirstFollowSets sets = FirstFollow().compute(grammar);

    expectSet(sets.first, "E", {"id"});
    expectSet(sets.first, "T", {"id"});
    expectSet(sets.follow, "E", {"+", EOF_SYMBOL});
    expectSet(sets.follow, "T", {"+", EOF_SYMBOL});
}

void testIndirectDependencyAndEmptyProduction() {
    // S -> A
    // A -> B
    // B -> c B | empty production
    Grammar grammar;
    grammar.startSymbol = "S";
    grammar.nonterminals = {"S", "A", "B"};
    grammar.terminals = {"c"};
    grammar.productions = {
        {"S", {{"A"}}},
        {"A", {{"B"}}},
        {"B", {{"c", "B"}, {}}}
    };

    const FirstFollowSets sets = FirstFollow().compute(grammar);

    expectSet(sets.first, "S", {"c", EPSILON});
    expectSet(sets.first, "A", {"c", EPSILON});
    expectSet(sets.first, "B", {"c", EPSILON});
    expectSet(sets.follow, "S", {EOF_SYMBOL});
    expectSet(sets.follow, "A", {EOF_SYMBOL});
    expectSet(sets.follow, "B", {EOF_SYMBOL});
}

} // namespace

int main() {
    std::cout << "Running FIRST/FOLLOW tests...\n";

    testNullableSequenceAndFollowPropagation();
    testNullablePrefixBeforeTerminal();
    testDirectLeftRecursion();
    testIndirectDependencyAndEmptyProduction();

    std::cout << "All FIRST/FOLLOW tests passed.\n";
    return 0;
}
