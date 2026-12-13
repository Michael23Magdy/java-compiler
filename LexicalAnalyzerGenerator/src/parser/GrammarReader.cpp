#include "parser/GrammarReader.h"
#include <stdexcept>

namespace compiler {
Grammar GrammarReader::readFile(const std::string& path) const {
    (void)path;
    // TODO(Member 1): Read and validate grammar text; infer terminals after collecting all LHS names.
    throw std::logic_error("TODO: GrammarReader::readFile");
}
}
