#include "parser/GrammarTransform.h"
#include <algorithm>
#include <set>

namespace compiler {
namespace {

const GrammarSymbol LAMBDA = "\\L";

bool isEpsilon(const Production& p) {
    return std::all_of(p.begin(), p.end(), [](const GrammarSymbol& s) { return s == LAMBDA; });
}

Production epsilonProduction() { return {LAMBDA}; }

std::string join(const Production& p) {
    if (isEpsilon(p)) return LAMBDA;
    std::string out;
    for (const auto& s : p) {
        if (!out.empty()) out += ' ';
        out += s;
    }
    return out;
}

std::string describe(const GrammarSymbol& lhs, const std::vector<Production>& alts) {
    std::string out = lhs + " ::=";
    for (size_t i = 0; i < alts.size(); ++i) {
        out += (i == 0 ? " " : " | ") + join(alts[i]);
    }
    return out;
}

void addUnique(std::vector<Production>& alts, const Production& p) {
    Production body = isEpsilon(p) ? epsilonProduction() : p;
    if (std::find(alts.begin(), alts.end(), body) == alts.end()) alts.push_back(body);
}

class Transformer {
public:
    explicit Transformer(const Grammar& g) : g_(g) {
        order_.push_back(g_.startSymbol);
        for (const auto& entry : g_.productions) {
            if (entry.first != g_.startSymbol) order_.push_back(entry.first);
        }
        for (auto& entry : g_.productions) {
            std::vector<Production> cleaned;
            for (const auto& p : entry.second) addUnique(cleaned, p);
            entry.second = cleaned;
        }
    }

    GrammarTransformResult run() {
        eliminateLeftRecursion();
        leftFactor();
        return {g_, notes_};
    }

private:
    Grammar g_;
    std::vector<GrammarSymbol> order_;
    std::vector<std::string> notes_;

    bool isNonterminal(const GrammarSymbol& s) const { return g_.productions.count(s) > 0; }

    GrammarSymbol freshName(const GrammarSymbol& base) {
        GrammarSymbol name = base + "'";
        while (g_.nonterminals.count(name) || g_.terminals.count(name) || g_.productions.count(name)) {
            name += "'";
        }
        g_.nonterminals.insert(name);
        g_.productions[name];
        return name;
    }

    // True if `from` can derive a sentential form that starts with `target`.
    bool leftReaches(const GrammarSymbol& from, const GrammarSymbol& target) const {
        std::set<GrammarSymbol> seen;
        std::vector<GrammarSymbol> stack{from};
        while (!stack.empty()) {
            GrammarSymbol cur = stack.back();
            stack.pop_back();
            if (!seen.insert(cur).second) continue;
            auto it = g_.productions.find(cur);
            if (it == g_.productions.end()) continue;
            for (const auto& p : it->second) {
                if (isEpsilon(p) || !isNonterminal(p.front())) continue;
                if (p.front() == target) return true;
                stack.push_back(p.front());
            }
        }
        return false;
    }

    void eliminateLeftRecursion() {
        for (size_t i = 0; i < order_.size(); ++i) {
            const GrammarSymbol ai = order_[i];
            if (!isNonterminal(ai)) continue;
            for (size_t j = 0; j < i; ++j) {
                substitute(ai, order_[j]);
            }
            removeImmediate(ai);
        }
    }

    // Replaces Ai -> Aj gamma with Aj's bodies, but only when Aj can lead back to Ai.
    // Substituting anywhere else is legal but only inflates the grammar.
    void substitute(const GrammarSymbol& ai, const GrammarSymbol& aj) {
        auto& alts = g_.productions[ai];
        bool needed = std::any_of(alts.begin(), alts.end(), [&](const Production& p) {
            return !isEpsilon(p) && p.front() == aj;
        });
        if (!needed || !leftReaches(aj, ai)) return;

        std::vector<Production> result;
        for (const auto& p : alts) {
            if (isEpsilon(p) || p.front() != aj) {
                addUnique(result, p);
                continue;
            }
            Production gamma(p.begin() + 1, p.end());
            for (const auto& delta : g_.productions[aj]) {
                Production body = isEpsilon(delta) ? Production{} : delta;
                body.insert(body.end(), gamma.begin(), gamma.end());
                addUnique(result, body.empty() ? epsilonProduction() : body);
            }
        }
        alts = result;
        notes_.push_back("Substituted " + aj + " into " + ai + ": " + describe(ai, alts));
    }

    void removeImmediate(const GrammarSymbol& a) {
        std::vector<Production> recursive, others;
        for (const auto& p : g_.productions[a]) {
            if (!isEpsilon(p) && p.front() == a) {
                if (p.size() == 1) {
                    notes_.push_back("Dropped useless production " + a + " ::= " + a);
                    continue;
                }
                recursive.emplace_back(p.begin() + 1, p.end());
            } else {
                others.push_back(p);
            }
        }
        if (recursive.empty()) {
            g_.productions[a] = others;
            return;
        }
        if (others.empty()) {
            notes_.push_back("Warning: every alternative of " + a +
                             " is left recursive, so it derives no string; left unchanged");
            return;
        }

        GrammarSymbol tail = freshName(a);
        std::vector<Production> newA, newTail;
        for (const auto& beta : others) {
            Production body = isEpsilon(beta) ? Production{} : beta;
            body.push_back(tail);
            addUnique(newA, body);
        }
        for (const auto& alpha : recursive) {
            Production body = alpha;
            body.push_back(tail);
            addUnique(newTail, body);
        }
        newTail.push_back(epsilonProduction());

        g_.productions[a] = newA;
        g_.productions[tail] = newTail;
        notes_.push_back("Removed left recursion: " + describe(a, newA) + " ; " + describe(tail, newTail));
    }

    void leftFactor() {
        std::vector<GrammarSymbol> worklist;
        for (const auto& nt : order_) {
            if (isNonterminal(nt)) worklist.push_back(nt);
        }
        for (const auto& entry : g_.productions) {
            if (std::find(worklist.begin(), worklist.end(), entry.first) == worklist.end()) {
                worklist.push_back(entry.first);
            }
        }
        for (size_t k = 0; k < worklist.size(); ++k) {
            const GrammarSymbol a = worklist[k];
            while (factorOnce(a, worklist)) {
            }
        }
    }

    // Factors out the longest prefix shared by the first group of alternatives
    // that start with the same symbol. Returns false when nothing is left to factor.
    bool factorOnce(const GrammarSymbol& a, std::vector<GrammarSymbol>& worklist) {
        const std::vector<Production> alts = g_.productions[a];
        for (size_t i = 0; i < alts.size(); ++i) {
            if (isEpsilon(alts[i])) continue;
            std::vector<size_t> group;
            for (size_t j = i; j < alts.size(); ++j) {
                if (!isEpsilon(alts[j]) && alts[j].front() == alts[i].front()) group.push_back(j);
            }
            if (group.size() < 2) continue;

            size_t prefixLen = alts[i].size();
            for (size_t idx : group) {
                size_t len = 0;
                while (len < prefixLen && len < alts[idx].size() && alts[idx][len] == alts[i][len]) ++len;
                prefixLen = len;
            }
            Production prefix(alts[i].begin(), alts[i].begin() + prefixLen);

            GrammarSymbol rest = freshName(a);
            std::vector<Production> restAlts;
            for (size_t idx : group) {
                Production suffix(alts[idx].begin() + prefixLen, alts[idx].end());
                addUnique(restAlts, suffix.empty() ? epsilonProduction() : suffix);
            }

            std::vector<Production> newA;
            for (size_t j = 0; j < alts.size(); ++j) {
                if (j == i) {
                    Production body = prefix;
                    body.push_back(rest);
                    newA.push_back(body);
                } else if (std::find(group.begin(), group.end(), j) == group.end()) {
                    newA.push_back(alts[j]);
                }
            }

            g_.productions[a] = newA;
            g_.productions[rest] = restAlts;
            worklist.push_back(rest);
            notes_.push_back("Left factored " + join(prefix) + ": " + describe(a, newA) + " ; " +
                             describe(rest, restAlts));
            return true;
        }
        return false;
    }
};

}

GrammarTransformResult GrammarTransform::makePredictive(const Grammar& grammar) const {
    GrammarTransformResult result = Transformer(grammar).run();
    if (result.notes.empty()) {
        result.notes.push_back("No left recursion or common prefixes found; grammar unchanged");
    }
    return result;
}
}
