#include "parser/GrammarTransform.h"
namespace compiler {
GrammarTransformResult GrammarTransform::makePredictive(const Grammar& grammar) const {
    // TODO(Member 4 / bonus): Return the transformed grammar and a human-readable change log.
    return {grammar, {"TODO: left recursion removal and left factoring"}};
}
}
