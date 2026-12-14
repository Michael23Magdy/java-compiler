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
};

std::runtime_error atLine(std::size_t line, const std::string& message) {
    return std::runtime_error("grammar line " + std::to_string(line) + ": " + message);
}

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
                        default: throw atLine(lineNumber, std::string("unsupported escape \\") + escaped + " in quoted terminal");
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
    return result;
}
}

Grammar GrammarReader::readFile(const std::string& path) const {
    std::ifstream input(path);
    if (!input) throw std::runtime_error("cannot open grammar file: " + path);

    struct RawRule { std::string lhs; std::vector<std::vector<Lexeme>> alternatives; std::size_t line; };
    std::vector<RawRule> rules;
    std::set<std::string> lhsNames;
    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(input, line)) {
        ++lineNumber;
        auto tokens = tokenize(line, lineNumber);
        if (tokens.empty()) continue;
        if (tokens.size() < 3 || tokens[0].kind != Lexeme::Kind::Word || tokens[1].kind != Lexeme::Kind::Define)
            throw atLine(lineNumber, "expected NONTERMINAL ::= production");
        RawRule rule{tokens[0].text, {}, lineNumber};
        lhsNames.insert(rule.lhs);
        rule.alternatives.emplace_back();
        for (std::size_t i = 2; i < tokens.size(); ++i) {
            if (tokens[i].kind == Lexeme::Kind::Bar) {
                if (rule.alternatives.back().empty()) throw atLine(lineNumber, "empty alternative; use \\L for epsilon");
                rule.alternatives.emplace_back();
            } else {
                if (tokens[i].kind == Lexeme::Kind::Define) throw atLine(lineNumber, "unexpected ::= in production");
                rule.alternatives.back().push_back(tokens[i]);
            }
        }
        if (rule.alternatives.back().empty()) throw atLine(lineNumber, "empty alternative; use \\L for epsilon");
        rules.push_back(std::move(rule));
    }
    if (input.bad()) throw std::runtime_error("error reading grammar file: " + path);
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
                    if (alternative.size() != 1) throw atLine(rule.line, "\\L must be the only symbol in an alternative");
                    production.emplace_back(GrammarEpsilon);
                } else {
                    if (lhsNames.count(symbol.text) == 0)
                        throw atLine(rule.line, "undefined nonterminal '" + symbol.text + "' (quote terminals)");
                    production.push_back(symbol.text);
                }
            }
            grammar.productions[rule.lhs].push_back(std::move(production));
        }
    }
    return grammar;
}
}
