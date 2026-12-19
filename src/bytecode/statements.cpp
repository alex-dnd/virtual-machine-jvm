#include "generator.h"

#include <type_traits>

namespace egg::bytecode::detail {
namespace {

SourceRange at_end(SourceRange range) { return {range.end, range.end}; }

} // namespace

bool Generator::block(const ast::Block &node) {
    scopes_.emplace_back();
    bool falls_through = true;
    for (const auto &stmt : node.statements) {
        falls_through = statement(*stmt);
        if (!falls_through)
            break;
    }
    if (falls_through)
        end_scopes(scopes_.size() - 1, at_end(node.range));
    scopes_.pop_back();
    return falls_through;
}

void Generator::end_scopes(std::size_t keep, SourceRange range) {
    for (auto depth = scopes_.size(); depth > keep; --depth) {
        const auto &slots = scopes_[depth - 1];
        for (auto slot = slots.rbegin(); slot != slots.rend(); ++slot)
            emit(Opcode::EndLocal, range, *slot);
    }
}

bool Generator::statement(const ast::Stmt &stmt) {
    return std::visit(
        [this, &stmt](const auto &node) -> bool {
            using Node = std::decay_t<decltype(node)>;
            if constexpr (std::is_same_v<Node, ast::Block>) {
                return block(node);
            } else if constexpr (std::is_same_v<Node, ast::VariableDecl>) {
                const Id type = type_id(node.type);
                if (node.initializer)
                    value(*node.initializer);
                else
                    emit(Opcode::Default, node.type.range, type);
                const Id local = declare_slot(node.name, type);
                emit(Opcode::StoreLocal, node.name.range, local);
                scopes_.back().push_back(local);
            } else if constexpr (std::is_same_v<Node, ast::AssignmentStmt>) {
                place(*node.target);
                value(*node.value);
                emit(Opcode::WritePlace, node.target->range);
            } else if constexpr (std::is_same_v<Node, ast::ExpressionStmt>) {
                value(*node.expression);
                if (function().code.back().opcode == Opcode::ExitText)
                    return false;
                if (type_of(*node.expression) != 0)
                    emit(Opcode::Drop, stmt.range);
            } else if constexpr (std::is_same_v<Node, ast::IfStmt>) {
                return branch(node);
            } else if constexpr (std::is_same_v<Node, ast::WhileStmt>) {
                loop(node, stmt.range);
            } else if constexpr (std::is_same_v<Node, ast::BreakStmt>) {
                end_scopes(loops_.back().scope_depth, stmt.range);
                loops_.back().breaks.push_back(emit(Opcode::Jump, stmt.range));
                return false;
            } else if constexpr (std::is_same_v<Node, ast::ContinueStmt>) {
                end_scopes(loops_.back().scope_depth, stmt.range);
                emit(Opcode::Jump, stmt.range, loops_.back().condition);
                return false;
            } else if constexpr (std::is_same_v<Node, ast::ReturnStmt>) {
                if (node.value)
                    value(*node.value);
                emit(node.value ? Opcode::ReturnValue : Opcode::Return, stmt.range);
                return false;
            }
            return true;
        },
        stmt.value);
}

bool Generator::branch(const ast::IfStmt &node) {
    value(*node.condition);
    const Id when_false = emit(Opcode::JumpIfFalse, node.condition->range);
    const bool then_falls_through = block(node.then_branch);
    if (std::holds_alternative<std::monostate>(node.else_branch)) {
        patch(when_false, pc());
        return true;
    }

    const auto skip_else =
        then_falls_through ? std::optional<Id>{emit(Opcode::Jump, node.range)} : std::nullopt;
    patch(when_false, pc());

    bool else_falls_through;
    if (const auto *otherwise = std::get_if<ast::Block>(&node.else_branch))
        else_falls_through = block(*otherwise);
    else
        else_falls_through = branch(*std::get<std::unique_ptr<ast::IfStmt>>(node.else_branch));

    if (skip_else)
        patch(*skip_else, pc());
    return then_falls_through || else_falls_through;
}

void Generator::loop(const ast::WhileStmt &node, SourceRange range) {
    const Id condition = pc();
    value(*node.condition);
    const Id skip_body = emit(Opcode::JumpIfFalse, node.condition->range);
    loops_.push_back({condition, scopes_.size(), {}});
    if (block(node.body))
        emit(Opcode::Jump, range, condition);
    const Id exit = pc();
    patch(skip_body, exit);
    for (const Id jump : loops_.back().breaks)
        patch(jump, exit);
    loops_.pop_back();
}

} // namespace egg::bytecode::detail
