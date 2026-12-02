#include "analyzer.h"

#include <stdexcept>

namespace egg::detail {

std::optional<SemanticType> Analyzer::expression(const ast::Expr & /*expr*/) {
    throw std::logic_error("TODO: expression");
}

std::optional<SemanticType> Analyzer::call(const ast::CallExpr & /*expr*/) {
    throw std::logic_error("TODO: call");
}

} // namespace egg::detail
