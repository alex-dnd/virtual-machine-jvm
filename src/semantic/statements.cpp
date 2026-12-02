#include "analyzer.h"

#include <stdexcept>

namespace egg::detail {

std::optional<Flow> Analyzer::block(const ast::Block & /*body*/) {
    throw std::logic_error("TODO: block");
}

std::optional<Flow> Analyzer::statement(const ast::Stmt & /*stmt*/) {
    throw std::logic_error("TODO: statement");
}

std::optional<Flow> Analyzer::branch(const ast::IfStmt & /*stmt*/) {
    throw std::logic_error("TODO: branch");
}

} // namespace egg::detail
