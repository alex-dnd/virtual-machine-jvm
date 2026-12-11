#include "analyzer.h"

#include <type_traits>
#include <utility>

namespace egg::detail {

std::optional<Flow> Analyzer::block(const ast::Block &body) {
    scopes_.emplace_back();
    Flow result = Flow::FallsThrough;

    for (const auto &statement_node : body.statements) {
        const auto flow = statement(*statement_node);
        if (!flow) {
            scopes_.pop_back();
            return std::nullopt;
        }
        if (*flow == Flow::Stops)
            result = Flow::Stops;
    }

    scopes_.pop_back();
    return result;
}

std::optional<Flow> Analyzer::statement(const ast::Stmt &stmt) {
    return std::visit(
        [this, &stmt](const auto &node) -> std::optional<Flow> {
            using Node = std::decay_t<decltype(node)>;

            if constexpr (std::is_same_v<Node, ast::Block>) {
                return block(node);
            } else if constexpr (std::is_same_v<Node, ast::VariableDecl>) {
                const auto type = value_type(node.type);
                if (!type)
                    return std::nullopt;

                if (node.initializer) {
                    const auto initializer_type = expression(*node.initializer);
                    if (!initializer_type)
                        return std::nullopt;
                    if (!convert(*node.initializer, *initializer_type, *type,
                                 ConversionContext::Storage)) {
                        fail(SemanticError::InvalidType, node.initializer->range,
                             "Initializer type does not match the variable type");
                        return std::nullopt;
                    }
                } else if (!require_default(*type, node.name.range)) {
                    return std::nullopt;
                }

                if (!declare_local(node.name, *type))
                    return std::nullopt;
                return Flow::FallsThrough;
            } else if constexpr (std::is_same_v<Node, ast::AssignmentStmt>) {
                if (!node.target || !node.value) {
                    fail(SemanticError::InvalidTarget, stmt.range,
                         "Assignment is missing its target or value");
                    return std::nullopt;
                }

                const auto target_type = expression(*node.target);
                if (!target_type)
                    return std::nullopt;
                if (info_.places.count(node.target.get()) == 0 ||
                    std::holds_alternative<ast::ThisExpr>(
                        unparenthesized(*node.target).value)) {
                    fail(SemanticError::InvalidTarget, node.target->range,
                         "Assignment target must be a mutable place");
                    return std::nullopt;
                }

                const auto value_type = expression(*node.value);
                if (!value_type)
                    return std::nullopt;
                if (!convert(*node.value, *value_type, *target_type, ConversionContext::Storage)) {
                    fail(SemanticError::InvalidType, node.value->range,
                         "Assigned value type does not match the target type");
                    return std::nullopt;
                }
                return Flow::FallsThrough;
            } else if constexpr (std::is_same_v<Node, ast::ExpressionStmt>) {
                if (!node.expression) {
                    fail(SemanticError::InvalidCall, stmt.range,
                         "Expression statement is empty");
                    return std::nullopt;
                }
                const auto &expression_node = unparenthesized(*node.expression);
                const auto *call_node = std::get_if<ast::CallExpr>(&expression_node.value);
                if (!call_node) {
                    fail(SemanticError::InvalidType, node.expression->range,
                         "Only a call can be used as a statement");
                    return std::nullopt;
                }

                const auto type = expression(*node.expression);
                if (!type)
                    return std::nullopt;

                const auto target = info_.calls.find(call_node);
                if (target != info_.calls.end() &&
                    std::holds_alternative<BuiltinFunction>(target->second) &&
                    std::get<BuiltinFunction>(target->second) == BuiltinFunction::Exit) {
                    return Flow::Stops;
                }
                return Flow::FallsThrough;
            } else if constexpr (std::is_same_v<Node, ast::IfStmt>) {
                return branch(node);
            } else if constexpr (std::is_same_v<Node, ast::WhileStmt>) {
                const auto condition_type = expression(*node.condition);
                if (!condition_type)
                    return std::nullopt;
                if (*condition_type != SemanticType::Bool) {
                    fail(SemanticError::InvalidType, node.condition->range,
                         "Loop condition must be bool");
                    return std::nullopt;
                }

                ++loop_depth_;
                const auto body_flow = block(node.body);
                --loop_depth_;
                if (!body_flow)
                    return std::nullopt;
                return Flow::FallsThrough;
            } else if constexpr (std::is_same_v<Node, ast::BreakStmt> ||
                                 std::is_same_v<Node, ast::ContinueStmt>) {
                if (loop_depth_ == 0) {
                    fail(SemanticError::InvalidControlFlow, stmt.range,
                         std::is_same_v<Node, ast::BreakStmt>
                             ? "'break' is only valid inside a loop"
                             : "'continue' is only valid inside a loop");
                    return std::nullopt;
                }
                return Flow::Stops;
            } else {
                static_assert(std::is_same_v<Node, ast::ReturnStmt>);
                if (!node.value) {
                    if (return_type_ != SemanticType::Void) {
                        fail(SemanticError::InvalidType, stmt.range,
                             "Function with a result must return a value");
                        return std::nullopt;
                    }
                    return Flow::Stops;
                }

                const auto returned_type = expression(*node.value);
                if (!returned_type)
                    return std::nullopt;
                if (return_type_ == SemanticType::Void) {
                    fail(SemanticError::InvalidType, node.value->range,
                         "Void function cannot return a value");
                    return std::nullopt;
                }
                if (!convert(*node.value, *returned_type, return_type_)) {
                    fail(SemanticError::InvalidType, node.value->range,
                         "Returned value does not match the function result type");
                    return std::nullopt;
                }
                return Flow::Stops;
            }
        },
        stmt.value);
}

std::optional<Flow> Analyzer::branch(const ast::IfStmt &stmt) {
    const auto condition_type = expression(*stmt.condition);
    if (!condition_type)
        return std::nullopt;
    if (*condition_type != SemanticType::Bool) {
        fail(SemanticError::InvalidType, stmt.condition->range,
             "Condition must have type bool");
        return std::nullopt;
    }

    const auto then_flow = block(stmt.then_branch);
    if (!then_flow)
        return std::nullopt;

    std::optional<Flow> else_flow;
    if (std::holds_alternative<std::monostate>(stmt.else_branch)) {
        else_flow = Flow::FallsThrough;
    } else if (const auto *else_block = std::get_if<ast::Block>(&stmt.else_branch)) {
        else_flow = block(*else_block);
    } else {
        const auto &nested_if = *std::get<std::unique_ptr<ast::IfStmt>>(stmt.else_branch);
        else_flow = branch(nested_if);
    }
    if (!else_flow)
        return std::nullopt;

    return *then_flow == Flow::Stops && *else_flow == Flow::Stops
               ? Flow::Stops
               : Flow::FallsThrough;
}

} // namespace egg::detail
