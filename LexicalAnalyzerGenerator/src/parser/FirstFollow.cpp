#include "parser/FirstFollow.h"

namespace compiler {
namespace {
const GrammarSymbol EPSILON = "\\L";
const GrammarSymbol END_OF_INPUT = "$";

bool addAllExceptEpsilon(std::set<GrammarSymbol>& destination,
                        const std::set<GrammarSymbol>& source) {
    bool changed = false;
    for (const auto& symbol : source) {
        if (symbol != EPSILON) {
            changed |= destination.insert(symbol).second;
        }
    }
    return changed;
}

std::set<GrammarSymbol> firstOfSequence(
    const Production& production,
    std::size_t begin,
    const Grammar& grammar,
    const std::map<GrammarSymbol, std::set<GrammarSymbol>>& first) {
    std::set<GrammarSymbol> result;
    bool sequenceIsNullable = true;

    for (std::size_t i = begin; i < production.size(); ++i) {
        const GrammarSymbol& symbol = production[i];

        // Epsilon is represented explicitly by the grammar reader, but an
        // empty production is accepted as well.
        if (symbol == EPSILON) {
            continue;
        }

        if (grammar.nonterminals.find(symbol) == grammar.nonterminals.end()) {
            result.insert(symbol);
            sequenceIsNullable = false;
            break;
        }

        const auto firstIt = first.find(symbol);
        if (firstIt == first.end()) {
            sequenceIsNullable = false;
            break;
        }

        addAllExceptEpsilon(result, firstIt->second);
        if (firstIt->second.find(EPSILON) == firstIt->second.end()) {
            sequenceIsNullable = false;
            break;
        }
    }

    if (sequenceIsNullable) {
        result.insert(EPSILON);
    }

    return result;
}
} // namespace

FirstFollowSets FirstFollow::compute(const Grammar& grammar) const {
    FirstFollowSets sets;

    for (const auto& nonterminal : grammar.nonterminals) {
        sets.first[nonterminal];
        sets.follow[nonterminal];
    }

    // FIRST: repeatedly propagate terminal symbols until no set changes.
    bool changed = true;
    while (changed) {
        changed = false;

        for (const auto& [lhs, alternatives] : grammar.productions) {
            auto firstIt = sets.first.find(lhs);
            if (firstIt == sets.first.end()) {
                continue;
            }

            for (const auto& production : alternatives) {
                const auto productionFirst = firstOfSequence(production, 0, grammar, sets.first);

                for (const auto& symbol : productionFirst) {
                    changed |= firstIt->second.insert(symbol).second;
                }
            }
        }
    }

    // The start symbol is followed by end-of-input.
    auto startFollowIt = sets.follow.find(grammar.startSymbol);
    if (startFollowIt != sets.follow.end()) {
        startFollowIt->second.insert(END_OF_INPUT);
    }

    // FOLLOW: propagate FIRST of each remaining suffix, and FOLLOW(lhs)
    // whenever that suffix can derive epsilon.
    changed = true;
    while (changed) {
        changed = false;

        for (const auto& [lhs, alternatives] : grammar.productions) {
            const auto lhsFollowIt = sets.follow.find(lhs);
            if (lhsFollowIt == sets.follow.end()) {
                continue;
            }

            for (const auto& production : alternatives) {
                for (std::size_t i = 0; i < production.size(); ++i) {
                    const GrammarSymbol& symbol = production[i];
                    if (grammar.nonterminals.find(symbol) == grammar.nonterminals.end()) {
                        continue;
                    }

                    const auto suffixFirst = firstOfSequence(production, i + 1, grammar, sets.first);

                    auto symbolFollowIt = sets.follow.find(symbol);
                    if (symbolFollowIt == sets.follow.end()) {
                        continue;
                    }

                    changed |= addAllExceptEpsilon(symbolFollowIt->second, suffixFirst);
                    if (suffixFirst.find(EPSILON) != suffixFirst.end()) {
                        changed |= addAllExceptEpsilon(symbolFollowIt->second,
                                                       lhsFollowIt->second);
                    }
                }
            }
        }
    }

    return sets;
}
} // namespace compiler
