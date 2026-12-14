#include "parser/ParsingTable.h"

#include <algorithm>
#include <iomanip>
#include <ostream>
#include <set>
#include <sstream>

namespace compiler {
namespace {

const GrammarSymbol EPSILON = "\\L";
const GrammarSymbol END_OF_INPUT = "$";

std::set<GrammarSymbol> firstOfProduction(
    const Production& production,
    const Grammar& grammar,
    const FirstFollowSets& sets) {

    std::set<GrammarSymbol> result;
    bool productionIsNullable = true;

    for (const auto& symbol : production) {
        if (symbol == EPSILON) {
            continue;
        }

        if (grammar.nonterminals.find(symbol) == grammar.nonterminals.end()) {
            result.insert(symbol);
            productionIsNullable = false;
            break;
        }

        const auto firstSetIterator = sets.first.find(symbol);
        if (firstSetIterator == sets.first.end()) {
            productionIsNullable = false;
            break;
        }

        for (const auto& firstSymbol : firstSetIterator->second) {
            if (firstSymbol != EPSILON) {
                result.insert(firstSymbol);
            }
        }

        if (firstSetIterator->second.find(EPSILON) ==
            firstSetIterator->second.end()) {
            productionIsNullable = false;
            break;
        }
    }

    if (productionIsNullable) {
        result.insert(EPSILON);
    }

    return result;
}

std::string formatProduction(const GrammarSymbol& lhs,
                             const Production& production) {
    std::ostringstream output;
    output << lhs << " ->";

    if (production.empty()) {
        output << " " << EPSILON;
        return output.str();
    }

    for (const auto& symbol : production) {
        output << " " << symbol;
    }

    return output.str();
}

} // namespace

TableBuildResult ParsingTableBuilder::build(
    const Grammar& grammar,
    const FirstFollowSets& sets) const {

    TableBuildResult result;

    for (const auto& nonterminal : grammar.nonterminals) {
        result.cells[nonterminal];
    }

    // Insert productions using FIRST of each right-hand side.
    for (const auto& [lhs, alternatives] : grammar.productions) {
        auto rowIterator = result.cells.find(lhs);
        if (rowIterator == result.cells.end()) {
            continue;
        }

        for (const auto& production : alternatives) {
            const auto productionFirst = firstOfProduction(production, grammar, sets);

            const auto insertProduction = [&](const GrammarSymbol& lookahead) {
                auto [cellIterator, inserted] = rowIterator->second.emplace(lookahead, ParsingTableCell{false, production});

                if (!inserted && !cellIterator->second.isSync && cellIterator->second.production != production) {
                    result.isLL1 = false;

                    const std::string conflict =
                        "Conflict at M[" + lhs + ", " + lookahead + "]: " +
                        formatProduction(lhs, cellIterator->second.production) +
                        " conflicts with " +
                        formatProduction(lhs, production);

                    if (std::find(result.conflicts.begin(), result.conflicts.end(), conflict) == result.conflicts.end()) {
                        result.conflicts.push_back(conflict);
                    }
                }
            };

            for (const auto& terminal : productionFirst) {
                if (terminal != EPSILON) {
                    insertProduction(terminal);
                }
            }

            // If the production can derive epsilon, use FOLLOW(lhs).
            if (productionFirst.find(EPSILON) != productionFirst.end()) {
                const auto followSetIterator = sets.follow.find(lhs);

                if (followSetIterator != sets.follow.end()) {
                    for (const auto& lookahead : followSetIterator->second) {
                        if (lookahead != EPSILON) {
                            insertProduction(lookahead);
                        }
                    }
                }
            }
        }
    }

    // Mark only still-empty FOLLOW cells as synchronization entries.
    for (const auto& nonterminal : grammar.nonterminals) {
        const auto followSetIterator = sets.follow.find(nonterminal);
        if (followSetIterator == sets.follow.end()) {
            continue;
        }

        auto& row = result.cells[nonterminal];

        for (const auto& lookahead : followSetIterator->second) {
            if (lookahead == EPSILON) {
                continue;
            }

            if (row.find(lookahead) == row.end()) {
                row.emplace(lookahead, ParsingTableCell{true, {}});
            }
        }
    }

    return result;
}

void printParsingTable(const Grammar& grammar,
                       const TableBuildResult& table,
                       std::ostream& out) {

    std::set<GrammarSymbol> columns = grammar.terminals;
    columns.erase(EPSILON);
    columns.insert(END_OF_INPUT);

    out << "Predictive Parsing Table\n\n";
    out << std::left << std::setw(18) << "Nonterminal";

    for (const auto& terminal : columns) {
        out << std::setw(24) << terminal;
    }
    out << '\n';

    for (const auto& nonterminal : grammar.nonterminals) {
        out << std::left << std::setw(18) << nonterminal;

        const auto rowIterator = table.cells.find(nonterminal);

        for (const auto& terminal : columns) {
            std::string cellText = "-";

            if (rowIterator != table.cells.end()) {
                const auto cellIterator = rowIterator->second.find(terminal);

                if (cellIterator != rowIterator->second.end()) {
                    if (cellIterator->second.isSync) {
                        cellText = "synch";
                    } else {
                        cellText = formatProduction(
                            nonterminal, cellIterator->second.production);
                    }
                }
            }

            out << std::setw(24) << cellText;
        }

        out << '\n';
    }

    out << '\n';

    if (table.isLL1) {
        out << "Grammar is LL(1).\n";
    } else {
        out << "Grammar is not LL(1).\n";
        out << "Conflicts:\n";

        for (const auto& conflict : table.conflicts) {
            out << "- " << conflict << '\n';
        }
    }
}

} // namespace compiler
