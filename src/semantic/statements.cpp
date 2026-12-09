#include "analyzer.h"

#include <memory>
#include <type_traits>
#include <variant>

namespace egg::detail {

std::optional<Flow> Analyzer::block(const ast::Block &body) {
    scopes_.emplace_back();
    Flow result = Flow::FallsThrough;
    for (const auto &stmt : body.statements) {
        // После первого Stops проверка продолжается: недостижимый код
        // тоже проходит статическую проверку, итог блока остаётся Stops.
        const auto flow = statement(*stmt);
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
                // Сначала тип и инициализатор, потом объявление:
                // поэтому в `int x = x;` обращение к x даёт UnknownName.
                const auto type = value_type(node.type);
                if (!type)
                    return std::nullopt;
                if (node.initializer) {
                    const auto init = expression(*node.initializer);
                    if (!init)
                        return std::nullopt;
                    if (*init != *type) {
                        fail(SemanticError::InvalidType, node.initializer->range,
                             "Initializer type does not match the variable type");
                        return std::nullopt;
                    }
                }
                if (!declare_local(node.name, *type))
                    return std::nullopt;
                return Flow::FallsThrough;
            } else if constexpr (std::is_same_v<Node, ast::AssignmentStmt>) {
                // В этом подмножестве цель — только локальное имя, можно в скобках.
                const ast::Expr *target = node.target.get();
                while (const auto *paren = std::get_if<ast::ParenthesizedExpr>(&target->value))
                    target = paren->expression.get();
                if (!std::holds_alternative<ast::NameExpr>(target->value)) {
                    fail(SemanticError::InvalidTarget, node.target->range,
                         "Only a local variable can be assigned");
                    return std::nullopt;
                }
                const auto target_type = expression(*node.target);
                if (!target_type)
                    return std::nullopt;
                const auto assigned = expression(*node.value);
                if (!assigned)
                    return std::nullopt;
                if (*target_type != *assigned) {
                    fail(SemanticError::InvalidType, node.value->range,
                         "Assigned value type does not match the variable type");
                    return std::nullopt;
                }
                return Flow::FallsThrough;
            } else if constexpr (std::is_same_v<Node, ast::ExpressionStmt>) {
                if (!std::holds_alternative<ast::CallExpr>(node.expression->value)) {
                    fail(SemanticError::InvalidType, node.expression->range,
                         "Only a call can be used as a statement");
                    return std::nullopt;
                }
                if (!expression(*node.expression))
                    return std::nullopt;
                return Flow::FallsThrough;
            } else if constexpr (std::is_same_v<Node, ast::IfStmt>) {
                return branch(node);
            } else if constexpr (std::is_same_v<Node, ast::WhileStmt>) {
                const auto condition = expression(*node.condition);
                if (!condition)
                    return std::nullopt;
                if (*condition != SemanticType::Bool) {
                    fail(SemanticError::InvalidType, node.condition->range,
                         "Loop condition must be bool");
                    return std::nullopt;
                }
                ++loop_depth_;
                const auto body = block(node.body);
                --loop_depth_;
                if (!body)
                    return std::nullopt;
                // Цикл консервативно не доказывает завершение пути.
                return Flow::FallsThrough;
            } else if constexpr (std::is_same_v<Node, ast::BreakStmt> ||
                                 std::is_same_v<Node, ast::ContinueStmt>) {
                if (loop_depth_ == 0) {
                    fail(SemanticError::InvalidControlFlow, stmt.range,
                         std::is_same_v<Node, ast::BreakStmt> ? "'break' outside of a loop"
                                                              : "'continue' outside of a loop");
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
                const auto type = expression(*node.value);
                if (!type)
                    return std::nullopt;
                if (return_type_ == SemanticType::Void) {
                    fail(SemanticError::InvalidType, node.value->range,
                         "Function without a result cannot return a value");
                    return std::nullopt;
                }
                if (*type != return_type_) {
                    fail(SemanticError::InvalidType, node.value->range,
                         "Returned value type does not match the function result");
                    return std::nullopt;
                }
                return Flow::Stops;
            }
        },
        stmt.value);
}

std::optional<Flow> Analyzer::branch(const ast::IfStmt &stmt) {
    const auto condition = expression(*stmt.condition);
    if (!condition)
        return std::nullopt;
    if (*condition != SemanticType::Bool) {
        fail(SemanticError::InvalidType, stmt.condition->range, "Condition must be bool");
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
        else_flow = branch(*std::get<std::unique_ptr<ast::IfStmt>>(stmt.else_branch));
    }
    if (!else_flow)
        return std::nullopt;

    // Путь завершён, только если завершают обе ветви.
    if (*then_flow == Flow::Stops && *else_flow == Flow::Stops)
        return Flow::Stops;
    return Flow::FallsThrough;
}

} // namespace egg::detail
