#include "parser/GrammarReader.h"

#include <cctype>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace compiler {
namespace {
struct Lexeme {
    enum class Kind { Word, Quoted, Define, Bar } kind;
    std::string text;
    std::size_t line = 0;  // source line, so errors in multi-line rules point at the right line
};

std::runtime_error atLine(std::size_t line, const std::string& message) {
    return std::runtime_error("grammar line " + std::to_string(line) + ": " + message);
}

// A backslash may escape any printable punctuation character (|, =, :, #, ', \, (, ...).
// Letters are not accepted, so a typo such as \q is still reported.
bool isReservedEscape(unsigned char c) { return std::ispunct(c) != 0; }

std::vector<Lexeme> tokenize(const std::string& line, std::size_t lineNumber) {
    std::vector<Lexeme> result;
    for (std::size_t i = 0; i < line.size();) {
        const unsigned char ch = static_cast<unsigned char>(line[i]);
        if (std::isspace(ch)) { ++i; continue; }
        if (line[i] == '#') break;
        if (line.compare(i, 3, "::=") == 0) {
            result.push_back({Lexeme::Kind::Define, "::="}); i += 3; continue;
        }
        if (line[i] == '|') { result.push_back({Lexeme::Kind::Bar, "|"}); ++i; continue; }
        if (line.compare(i, 2, "\\L") == 0) {
            result.push_back({Lexeme::Kind::Word, "\\L"}); i += 2; continue;
        }
        // Spec: "Any reserved symbol needed to be used within the language, is preceded by an
        // escape backslash character." Outside quotes, \| \= \::= \# \' \\ ... are terminals.
        if (line[i] == '\\') {
            if (i + 1 == line.size()) throw atLine(lineNumber, "unfinished escape: '\\' at end of line");
            if (line.compare(i + 1, 3, "::=") == 0) {
                result.push_back({Lexeme::Kind::Quoted, "::="}); i += 4; continue;
            }
            const unsigned char next = static_cast<unsigned char>(line[i + 1]);
            if (!isReservedEscape(next))
                throw atLine(lineNumber, std::string("unsupported escape \\") + line[i + 1] + " outside quotes");
            result.push_back({Lexeme::Kind::Quoted, std::string(1, line[i + 1])}); i += 2; continue;
        }
        if (line[i] == '\'') {
            ++i;
            std::string value;
            bool closed = false;
            while (i < line.size()) {
                char c = line[i++];
                if (c == '\'') { closed = true; break; }
                if (c == '\\') {
                    if (i == line.size()) throw atLine(lineNumber, "unfinished escape in quoted terminal");
                    const char escaped = line[i++];
                    switch (escaped) {
                        case 'n': value.push_back('\n'); break;
                        case 'r': value.push_back('\r'); break;
                        case 't': value.push_back('\t'); break;
                        case '\\': value.push_back('\\'); break;
                        case '\'': value.push_back('\''); break;
                        default:
                            // \| \= \# \: ... : an escaped reserved (punctuation) symbol stands for itself.
                            if (isReservedEscape(static_cast<unsigned char>(escaped))) { value.push_back(escaped); break; }
                            throw atLine(lineNumber, std::string("unsupported escape \\") + escaped + " in quoted terminal");
                    }
                } else value.push_back(c);
            }
            if (!closed) throw atLine(lineNumber, "unterminated quoted terminal");
            if (value.empty()) throw atLine(lineNumber, "empty quoted terminal is not allowed");
            result.push_back({Lexeme::Kind::Quoted, std::move(value)});
            continue;
        }
        if (std::isalpha(ch) || line[i] == '_') {
            const auto begin = i++;
            while (i < line.size()) {
                const unsigned char next = static_cast<unsigned char>(line[i]);
                if (!std::isalnum(next) && line[i] != '_') break;
                ++i;
            }
            result.push_back({Lexeme::Kind::Word, line.substr(begin, i - begin)});
            continue;
        }
        throw atLine(lineNumber, std::string("unexpected character '") + line[i] + "'");
    }
    for (auto& lexeme : result) lexeme.line = lineNumber;
    return result;
}

bool startsRule(const std::vector<Lexeme>& tokens) {
    return tokens.size() >= 2 && tokens[0].kind == Lexeme::Kind::Word && tokens[0].text != "\\L" &&
           tokens[1].kind == Lexeme::Kind::Define;
}
}

Grammar GrammarReader::readFile(const std::string& path) const {
    std::ifstream input(path);
    if (!input) throw std::runtime_error("cannot open grammar file: " + path);

    struct RawRule { std::string lhs; std::vector<std::vector<Lexeme>> alternatives; std::size_t line; };
    std::vector<RawRule> rules;
    std::set<std::string> lhsNames;

    // A rule starts on a line of the form NONTERMINAL ::= ... . Any other non-empty line continues
    // the rule above it (spec: "Production rule can be expanded over many lines"), for example
    //     STATEMENT ::= DECLARATION
    //                 | IF
    //                 | WHILE
    // The right side of the current rule is collected here and split into alternatives once it ends.
    std::string pendingLhs;
    std::size_t pendingLine = 0;
    std::vector<Lexeme> pendingBody;
    auto finishRule = [&]() {
        if (pendingLhs.empty()) return;
        if (pendingBody.empty()) throw atLine(pendingLine, "expected NONTERMINAL ::= production");
        RawRule rule{pendingLhs, {}, pendingLine};
        rule.alternatives.emplace_back();
        for (const auto& token : pendingBody) {
            if (token.kind == Lexeme::Kind::Bar) {
                if (rule.alternatives.back().empty()) throw atLine(token.line, "empty alternative; use \\L for epsilon");
                rule.alternatives.emplace_back();
            } else {
                if (token.kind == Lexeme::Kind::Define) throw atLine(token.line, "unexpected ::= in production");
                rule.alternatives.back().push_back(token);
            }
        }
        if (rule.alternatives.back().empty())
            throw atLine(pendingBody.back().line, "empty alternative; use \\L for epsilon");
        rules.push_back(std::move(rule));
        pendingLhs.clear();
        pendingBody.clear();
    };

    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(input, line)) {
        ++lineNumber;
        auto tokens = tokenize(line, lineNumber);
        if (tokens.empty()) continue;
        if (startsRule(tokens)) {
            finishRule();
            pendingLhs = tokens[0].text;
            pendingLine = lineNumber;
            lhsNames.insert(pendingLhs);
            pendingBody.assign(tokens.begin() + 2, tokens.end());
        } else if (!pendingLhs.empty()) {
            pendingBody.insert(pendingBody.end(), tokens.begin(), tokens.end());
        } else {
            throw atLine(lineNumber, "expected NONTERMINAL ::= production");
        }
    }
    if (input.bad()) throw std::runtime_error("error reading grammar file: " + path);
    finishRule();
    if (rules.empty()) throw std::runtime_error("grammar file contains no productions: " + path);

    Grammar grammar;
    grammar.startSymbol = rules.front().lhs;
    grammar.nonterminals = lhsNames;
    for (const auto& rule : rules) {
        for (const auto& alternative : rule.alternatives) {
            Production production;
            for (const auto& symbol : alternative) {
                if (symbol.kind == Lexeme::Kind::Quoted) {
                    production.push_back(symbol.text);
                    grammar.terminals.insert(symbol.text);
                } else if (symbol.text == "\\L") {
                    if (alternative.size() != 1) throw atLine(symbol.line, "\\L must be the only symbol in an alternative");
                    production.emplace_back(GrammarEpsilon);
                } else {
                    if (lhsNames.count(symbol.text) == 0)
                        throw atLine(symbol.line, "undefined nonterminal '" + symbol.text + "' (quote terminals)");
                    production.push_back(symbol.text);
                }
            }
            grammar.productions[rule.lhs].push_back(std::move(production));
        }
    }
    return grammar;
}
}
