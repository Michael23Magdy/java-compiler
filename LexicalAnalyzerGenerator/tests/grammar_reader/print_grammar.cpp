#include "parser/GrammarReader.h"

#include <iostream>
#include <string>

namespace {
std::string display(const std::string& value) {
    std::string result;
    for (char ch : value) {
        switch (ch) {
            case '\n': result += "\\n"; break;
            case '\r': result += "\\r"; break;
            case '\t': result += "\\t"; break;
            case '\\': result += "\\\\"; break;
            case '\'': result += "\\'"; break;
            default: result += ch;
        }
    }
    return result;
}
}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: grammar_reader_demo <grammar-file>\n";
        return 2;
    }
    try {
        const compiler::Grammar grammar = compiler::GrammarReader{}.readFile(argv[1]);
        std::cout << "startSymbol: " << grammar.startSymbol << "\nnonterminals:";
        for (const auto& symbol : grammar.nonterminals) std::cout << ' ' << symbol;
        std::cout << "\nterminals:";
        for (const auto& symbol : grammar.terminals) std::cout << ' ' << display(symbol);
        std::cout << "\nproductions:\n";
        for (const auto& [lhs, alternatives] : grammar.productions) {
            std::cout << "  " << lhs << " -> ";
            for (std::size_t i = 0; i < alternatives.size(); ++i) {
                if (i) std::cout << " | ";
                for (std::size_t j = 0; j < alternatives[i].size(); ++j) {
                    if (j) std::cout << ' ';
                    std::cout << display(alternatives[i][j]);
                }
            }
            std::cout << '\n';
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
