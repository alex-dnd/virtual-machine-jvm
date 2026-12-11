#include "generator.h"

#include <charconv>
#include <type_traits>

namespace egg::bytecode::detail {
namespace {

const ast::Expr &unparenthesized(const ast::Expr &expr) {
    const auto *node = &expr;
    while (const auto *paren = std::get_if<ast::ParenthesizedExpr>(&node->value))
        node = paren->expression.get();
    return *node;
}

std::uint64_t magnitude(const ast::IntegerLiteral &literal) {
    std::uint64_t result = 0;
    const auto *end = literal.digits.data() + literal.digits.size();
    const auto parsed = std::from_chars(literal.digits.data(), end, result);
    if (parsed.ec != std::errc{} || parsed.ptr != end)
        throw std::logic_error("Invalid analyzed integer literal");
    return result;
}

Builtin builtin_id(BuiltinFunction builtin) {
    switch (builtin) {
    case BuiltinFunction::Print:
        return Builtin::Print;
    case BuiltinFunction::Println:
        return Builtin::Println;
    case BuiltinFunction::ReadInt:
        return Builtin::ReadInt;
    case BuiltinFunction::ReadLine:
        return Builtin::ReadLine;
    case BuiltinFunction::VectorEmpty:
        return Builtin::VectorEmpty;
    case BuiltinFunction::VectorPush:
        return Builtin::VectorPush;
    case BuiltinFunction::VectorPop:
        return Builtin::VectorPop;
    case BuiltinFunction::VectorRemove:
        return Builtin::VectorRemove;
    case BuiltinFunction::VectorClear:
        return Builtin::VectorClear;
    case BuiltinFunction::Exit:
        break;
    }
    throw std::logic_error("Unknown bytecode builtin");
}

} // namespace

std::optional<Id> Generator::receiver(const ast::Expr &expr) {
    if (info_.places.count(&expr)) {
        place(expr);
        return std::nullopt;
    }
    value(expr);
    const Id temporary = allocate_slot(type_of(expr));
    emit(Opcode::StoreLocal, expr.range, temporary);
    emit(Opcode::LocalPlace, expr.range, temporary);
    return temporary;
}

void Generator::release_receiver(std::optional<Id> temporary, SourceRange range) {
    if (temporary)
        emit(Opcode::EndLocal, range, *temporary);
}

void Generator::place(const ast::Expr &expr) {
    const auto &node = unparenthesized(expr);
    if (const auto *name = std::get_if<ast::NameExpr>(&node.value)) {
        emit(Opcode::LocalPlace, expr.range, slot(name->name));
    } else if (std::holds_alternative<ast::ThisExpr>(node.value)) {
        emit(Opcode::ThisPlace, expr.range);
    } else if (const auto *field = std::get_if<ast::MemberExpr>(&node.value)) {
        place(*field->receiver);
        emit(Opcode::FieldPlace, field->member.range, fields_.at(info_.field_bindings.at(field)));
    } else if (const auto *index = std::get_if<ast::IndexExpr>(&node.value)) {
        place(*index->receiver);
        value(*index->index);
        emit(Opcode::IndexPlace, index->index->range);
    } else {
        throw std::logic_error("Expression is not a place");
    }
}

void Generator::value(const ast::Expr &expr) {
    std::visit(
        [this, &expr](const auto &node) {
            using Node = std::decay_t<decltype(node)>;
            if constexpr (std::is_same_v<Node, ast::IntegerLiteral>) {
                emit(Opcode::Const, expr.range,
                     constant(static_cast<std::int64_t>(magnitude(node))));
            } else if constexpr (std::is_same_v<Node, ast::BooleanLiteral> ||
                                 std::is_same_v<Node, ast::CharacterLiteral> ||
                                 std::is_same_v<Node, ast::TextLiteral>) {
                emit(Opcode::Const, expr.range, constant(node.value));
            } else if constexpr (std::is_same_v<Node, ast::NameExpr>) {
                emit(Opcode::LoadLocal, expr.range, slot(node.name));
            } else if constexpr (std::is_same_v<Node, ast::ThisExpr>) {
                place(expr);
                emit(Opcode::ReadPlace, expr.range);
            } else if constexpr (std::is_same_v<Node, ast::ParenthesizedExpr>) {
                value(*node.expression);
            } else if constexpr (std::is_same_v<Node, ast::UnaryExpr>) {
                if (node.op == ast::UnaryOp::Negate) {
                    const auto *literal = std::get_if<ast::IntegerLiteral>(&node.operand->value);
                    constexpr auto min_magnitude =
                        static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) + 1;
                    if (literal && magnitude(*literal) == min_magnitude) {
                        emit(Opcode::Const, expr.range,
                             constant(std::numeric_limits<std::int64_t>::min()));
                        return;
                    }
                }
                value(*node.operand);
                emit(node.op == ast::UnaryOp::Negate ? Opcode::INeg : Opcode::Not,
                     node.operator_range);
            } else if constexpr (std::is_same_v<Node, ast::BinaryExpr>) {
                binary(node);
            } else if constexpr (std::is_same_v<Node, ast::CallExpr>) {
                call(node, expr.range);
            } else if constexpr (std::is_same_v<Node, ast::MemberExpr>) {
                const auto temporary = receiver(*node.receiver);
                const auto field = info_.field_bindings.find(&node);
                if (field == info_.field_bindings.end()) {
                    emit(Opcode::Builtin, node.member.range, static_cast<Id>(Builtin::VectorSize));
                } else {
                    emit(Opcode::FieldPlace, node.member.range, fields_.at(field->second));
                    emit(Opcode::ReadPlace, expr.range);
                }
                release_receiver(temporary, expr.range);
            } else if constexpr (std::is_same_v<Node, ast::IndexExpr>) {
                const auto temporary = receiver(*node.receiver);
                value(*node.index);
                emit(Opcode::IndexPlace, node.index->range);
                emit(Opcode::ReadPlace, expr.range);
                release_receiver(temporary, expr.range);
            } else if constexpr (std::is_same_v<Node, ast::VectorLiteral>) {
                for (const auto &element : node.elements)
                    value(*element);
                emit(Opcode::MakeVector, expr.range, type_of(expr), narrow(node.elements.size()));
            }
        },
        expr.value);

    const auto conversion = info_.implicit_conversions.find(&expr);
    if (conversion != info_.implicit_conversions.end())
        emit(conversion->second == SemanticType::Int ? Opcode::CharToInt : Opcode::IntToChar,
             expr.range);
}

void Generator::binary(const ast::BinaryExpr &node) {
    using Op = ast::BinaryOp;
    const auto range = node.operator_range;
    value(*node.left);

    if (node.op == Op::LogicalAnd || node.op == Op::LogicalOr) {
        const bool is_or = node.op == Op::LogicalOr;
        const Id short_circuit = emit(is_or ? Opcode::JumpIfTrue : Opcode::JumpIfFalse, range);
        value(*node.right);
        const Id skip_constant = emit(Opcode::Jump, range);
        patch(short_circuit, pc());
        emit(Opcode::Const, range, constant(is_or));
        patch(skip_constant, pc());
        return;
    }

    value(*node.right);
    switch (node.op) {
    case Op::Add:
        emit(Opcode::IAdd, range);
        return;
    case Op::Subtract:
        emit(Opcode::ISub, range);
        return;
    case Op::Multiply:
        emit(Opcode::IMul, range);
        return;
    case Op::Divide:
        emit(Opcode::IDiv, range);
        return;
    case Op::Remainder:
        emit(Opcode::IRem, range);
        return;
    default:
        break;
    }

    Comparison comparison;
    switch (node.op) {
    case Op::Equal:
        comparison = Comparison::Equal;
        break;
    case Op::NotEqual:
        comparison = Comparison::NotEqual;
        break;
    case Op::Less:
        comparison = Comparison::Less;
        break;
    case Op::LessEqual:
        comparison = Comparison::LessEqual;
        break;
    case Op::Greater:
        comparison = Comparison::Greater;
        break;
    case Op::GreaterEqual:
        comparison = Comparison::GreaterEqual;
        break;
    default:
        throw std::logic_error("Unknown comparison");
    }
    emit(Opcode::Compare, range, static_cast<Id>(comparison), type_of(*node.left));
}

void Generator::call(const ast::CallExpr &node, SourceRange range) {
    const auto &target = info_.calls.at(&node);
    Opcode opcode;
    Id argument;
    bool needs_receiver = false;
    if (const auto *fn = std::get_if<const ast::FunctionDecl *>(&target)) {
        argument = functions_.at(*fn);
        needs_receiver = module_.functions.at(argument).kind == FunctionKind::Method;
        opcode = needs_receiver ? Opcode::CallMethod : Opcode::Call;
    } else if (const auto *cls = std::get_if<const ast::ClassDecl *>(&target)) {
        opcode = Opcode::Construct;
        argument = classes_.at(*cls);
    } else {
        const auto builtin = std::get<BuiltinFunction>(target);
        if (builtin == BuiltinFunction::Exit) {
            const auto &literal = std::get<ast::TextLiteral>(node.arguments.front()->value);
            emit(Opcode::ExitText, range, constant(literal.value));
            return;
        }
        opcode = Opcode::Builtin;
        argument = static_cast<Id>(builtin_id(builtin));
        needs_receiver =
            std::holds_alternative<ast::MemberExpr>(unparenthesized(*node.callee).value);
    }

    std::optional<Id> temporary;
    if (needs_receiver) {
        const auto &member = std::get<ast::MemberExpr>(unparenthesized(*node.callee).value);
        temporary = receiver(*member.receiver);
    }
    for (const auto &parameter : node.arguments)
        value(*parameter);
    emit(opcode, range, argument);
    release_receiver(temporary, range);
}

} // namespace egg::bytecode::detail
