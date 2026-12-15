#include "parser/ParsingTable.h"

#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>

namespace {

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

const compiler::ParsingTableCell* findCell(
    const compiler::TableBuildResult& table,
    const compiler::GrammarSymbol& nonterminal,
    const compiler::GrammarSymbol& lookahead) {

    const auto row = table.cells.find(nonterminal);
    if (row == table.cells.end()) {
        return nullptr;
    }

    const auto cell = row->second.find(lookahead);
    if (cell == row->second.end()) {
        return nullptr;
    }

    return &cell->second;
}

void testOrdinaryAndEpsilonProductions() {
    using namespace compiler;

    Grammar grammar;
    grammar.startSymbol = "S";
    grammar.nonterminals = {"S", "A"};
    grammar.terminals = {"a", "b"};
    grammar.productions["S"] = {{"a", "A"}};
    grammar.productions["A"] = {{"b"}, {"\\L"}};

    FirstFollowSets sets;
    sets.first["S"] = {"a"};
    sets.first["A"] = {"b", "\\L"};
    sets.follow["S"] = {"$"};
    sets.follow["A"] = {"$"};

    const auto table = ParsingTableBuilder{}.build(grammar, sets);

    expect(table.isLL1, "ordinary grammar should be LL(1)");
    expect(table.conflicts.empty(), "ordinary grammar should have no conflicts");

    const auto* sA = findCell(table, "S", "a");
    expect(sA != nullptr && !sA->isSync &&
               sA->production == Production({"a", "A"}),
           "M[S,a] should contain S -> a A");

    const auto* aB = findCell(table, "A", "b");
    expect(aB != nullptr && !aB->isSync &&
               aB->production == Production({"b"}),
           "M[A,b] should contain A -> b");

    const auto* aEof = findCell(table, "A", "$");
    expect(aEof != nullptr && !aEof->isSync &&
               aEof->production == Production({"\\L"}),
           "M[A,$] should contain the epsilon production");

    const auto* sEof = findCell(table, "S", "$");
    expect(sEof != nullptr && sEof->isSync,
           "M[S,$] should be synch because it is empty and $ is in FOLLOW(S)");
}

void testSynchronizationCells() {
    using namespace compiler;

    Grammar grammar;
    grammar.startSymbol = "S";
    grammar.nonterminals = {"S", "A"};
    grammar.terminals = {"a", "b", "c"};
    grammar.productions["S"] = {{"a", "A"}};
    grammar.productions["A"] = {{"b"}};

    FirstFollowSets sets;
    sets.first["S"] = {"a"};
    sets.first["A"] = {"b"};
    sets.follow["S"] = {"$"};
    sets.follow["A"] = {"c", "$"};

    const auto table = ParsingTableBuilder{}.build(grammar, sets);

    const auto* aC = findCell(table, "A", "c");
    const auto* aEof = findCell(table, "A", "$");

    expect(aC != nullptr && aC->isSync,
           "empty M[A,c] should be marked synch");
    expect(aEof != nullptr && aEof->isSync,
           "empty M[A,$] should be marked synch");
}

void testConflictDetection() {
    using namespace compiler;

    Grammar grammar;
    grammar.startSymbol = "S";
    grammar.nonterminals = {"S"};
    grammar.terminals = {"a", "b"};
    grammar.productions["S"] = {{"a"}, {"a", "b"}};

    FirstFollowSets sets;
    sets.first["S"] = {"a"};
    sets.follow["S"] = {"$"};

    const auto table = ParsingTableBuilder{}.build(grammar, sets);

    expect(!table.isLL1, "grammar with competing productions should not be LL(1)");
    expect(!table.conflicts.empty(), "conflict diagnostic should be retained");

    const auto* cell = findCell(table, "S", "a");
    expect(cell != nullptr && !cell->isSync &&
               cell->production == Production({"a"}),
           "first production should remain in the conflicting cell");
}

void testEmptyProductionAndPrinting() {
    using namespace compiler;

    Grammar grammar;
    grammar.startSymbol = "S";
    grammar.nonterminals = {"S", "A"};
    grammar.terminals = {"a"};
    grammar.productions["S"] = {Production{}};
    grammar.productions["A"] = {{"a"}};

    FirstFollowSets sets;
    sets.first["S"] = {"\\L"};
    sets.first["A"] = {"a"};
    sets.follow["S"] = {"$"};
    sets.follow["A"] = {"$"};

    const auto table = ParsingTableBuilder{}.build(grammar, sets);
    const auto* cell = findCell(table, "S", "$");

    expect(cell != nullptr && !cell->isSync && cell->production.empty(),
           "an empty RHS should be stored as an epsilon production");

    std::ostringstream output;
    printParsingTable(grammar, table, output);

    expect(output.str().find("S -> \\L") != std::string::npos,
           "printing should display an empty production as epsilon");
    expect(output.str().find("synch") != std::string::npos,
           "printing should display synchronization cells");
}

} // namespace

int main() {
    std::cout << "Running parsing-table tests...\n";

    testOrdinaryAndEpsilonProductions();
    testSynchronizationCells();
    testConflictDetection();
    testEmptyProductionAndPrinting();

    if (failures != 0) {
        std::cerr << failures << " parsing-table test(s) failed.\n";
        return EXIT_FAILURE;
    }

    std::cout << "All parsing-table tests passed.\n";
    return EXIT_SUCCESS;
}
