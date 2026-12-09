#include "analyzer.h"

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

namespace egg::detail {

std::optional<SemanticType> Analyzer::expression(const ast::Expr &expr) {
    const auto annotate = [this, &expr](SemanticType type) {
        info_.expression_types.insert_or_assign(&expr, type);
        return std::optional<SemanticType>{type};
    };

    const auto invalid_type = [this](SourceRange range) {
        fail(SemanticError::InvalidType, range, "Invalid operand types");
        return std::optional<SemanticType>{};
    };

    const auto integer_fits = [this](const ast::IntegerLiteral &literal,
                                     std::uint64_t limit,
                                     SourceRange range) {
        // Do not convert through a signed type: the magnitude of INT64_MIN
        // is one greater than INT64_MAX and is only accepted under unary '-'.
        std::uint64_t value = 0;
        for (const char digit_character : literal.digits) {
            if (digit_character < '0' || digit_character > '9') {
                fail(SemanticError::IntegerOutOfRange, range,
                     "Invalid decimal integer literal");
                return false;
            }

            const auto digit = static_cast<std::uint64_t>(digit_character - '0');
            if (value > limit / 10U ||
                (value == limit / 10U && digit > limit % 10U)) {
                fail(SemanticError::IntegerOutOfRange, range,
                     "Integer literal is outside the int64 range");
                return false;
            }
            value = value * 10U + digit;
        }
        return true;
    };

    return std::visit(
        [this, &expr, &annotate, &invalid_type, &integer_fits](const auto &node)
            -> std::optional<SemanticType> {
            using Node = std::decay_t<decltype(node)>;

            if constexpr (std::is_same_v<Node, ast::IntegerLiteral>) {
                constexpr auto max_int = static_cast<std::uint64_t>(
                    std::numeric_limits<std::int64_t>::max());
                if (!integer_fits(node, max_int, expr.range))
                    return std::nullopt;
                return annotate(SemanticType::Int);
            } else if constexpr (std::is_same_v<Node, ast::BooleanLiteral>) {
                return annotate(SemanticType::Bool);
            } else if constexpr (std::is_same_v<Node, ast::NameExpr>) {
                const auto binding = lookup_local(node.name);
                if (!binding)
                    return std::nullopt;
                return annotate(binding->type);
            } else if constexpr (std::is_same_v<Node, ast::ParenthesizedExpr>) {
                const auto type = expression(*node.expression);
                if (!type)
                    return std::nullopt;
                return annotate(*type);
            } else if constexpr (std::is_same_v<Node, ast::UnaryExpr>) {
                std::optional<SemanticType> operand_type;

                if (node.op == ast::UnaryOp::Negate) {
                    if (const auto *literal = std::get_if<ast::IntegerLiteral>(
                            &node.operand->value)) {
                        constexpr auto min_magnitude =
                            static_cast<std::uint64_t>(
                                std::numeric_limits<std::int64_t>::max()) + 1U;
                        if (!integer_fits(*literal, min_magnitude,
                                          node.operand->range)) {
                            return std::nullopt;
                        }
                        // The exceptional magnitude is accepted only as the
                        // immediate operand of unary minus. It still has an
                        // Int annotation as an operand in this expression.
                        info_.expression_types.insert_or_assign(
                            node.operand.get(), SemanticType::Int);
                        operand_type = SemanticType::Int;
                    }
                }

                if (!operand_type) {
                    operand_type = expression(*node.operand);
                    if (!operand_type)
                        return std::nullopt;
                }

                if (node.op == ast::UnaryOp::Negate &&
                    *operand_type == SemanticType::Int) {
                    return annotate(SemanticType::Int);
                }
                if (node.op == ast::UnaryOp::LogicalNot &&
                    *operand_type == SemanticType::Bool) {
                    return annotate(SemanticType::Bool);
                }
                return invalid_type(node.operator_range);
            } else if constexpr (std::is_same_v<Node, ast::BinaryExpr>) {
                // Static checking visits both operands, from left to right;
                // runtime short-circuiting does not change this requirement.
                const auto left_type = expression(*node.left);
                if (!left_type)
                    return std::nullopt;

                const auto right_type = expression(*node.right);
                if (!right_type)
                    return std::nullopt;

                switch (node.op) {
                case ast::BinaryOp::Multiply:
                case ast::BinaryOp::Divide:
                case ast::BinaryOp::Remainder:
                case ast::BinaryOp::Add:
                case ast::BinaryOp::Subtract:
                    if (*left_type == SemanticType::Int &&
                        *right_type == SemanticType::Int) {
                        return annotate(SemanticType::Int);
                    }
                    return invalid_type(node.operator_range);

                case ast::BinaryOp::Less:
                case ast::BinaryOp::LessEqual:
                case ast::BinaryOp::Greater:
                case ast::BinaryOp::GreaterEqual:
                    if (*left_type == SemanticType::Int &&
                        *right_type == SemanticType::Int) {
                        return annotate(SemanticType::Bool);
                    }
                    return invalid_type(node.operator_range);

                case ast::BinaryOp::Equal:
                case ast::BinaryOp::NotEqual:
                    if (*left_type == *right_type &&
                        (*left_type == SemanticType::Int ||
                         *left_type == SemanticType::Bool)) {
                        return annotate(SemanticType::Bool);
                    }
                    return invalid_type(node.operator_range);

                case ast::BinaryOp::LogicalAnd:
                case ast::BinaryOp::LogicalOr:
                    if (*left_type == SemanticType::Bool &&
                        *right_type == SemanticType::Bool) {
                        return annotate(SemanticType::Bool);
                    }
                    return invalid_type(node.operator_range);
                }
            } else if constexpr (std::is_same_v<Node, ast::CallExpr>) {
                const auto type = call(node);
                if (!type)
                    return std::nullopt;
                return annotate(*type);
            } else {
                // Classes, this, char/text literals, member access, indexing,
                // and vector literals are deliberately outside this stage.
                fail(SemanticError::UnsupportedFeature, expr.range,
                     "Expression is not supported in this semantic stage");
                return std::nullopt;
            }

            // All BinaryOp enumerators are handled above.
            return std::nullopt;
        },
        expr.value);
}

std::optional<SemanticType> Analyzer::call(const ast::CallExpr &expr) {
    if (!expr.callee) {
        fail(SemanticError::InvalidCall, {}, "Call has no callee");
        return std::nullopt;
    }

    // Parentheses do not turn a function name into a value. They may still
    // surround a direct function designator in callee position.
    const ast::Expr *callee = expr.callee.get();
    while (const auto *parenthesized =
               std::get_if<ast::ParenthesizedExpr>(&callee->value)) {
        if (!parenthesized->expression) {
            fail(SemanticError::InvalidCall, callee->range,
                 "Call has an invalid callee");
            return std::nullopt;
        }
        callee = parenthesized->expression.get();
    }

    const auto *name = std::get_if<ast::NameExpr>(&callee->value);
    if (!name) {
        // For a computed callee, first validate the expression itself. A
        // member access, for example, reports UnsupportedFeature here.
        const auto callee_type = expression(*expr.callee);
        if (!callee_type)
            return std::nullopt;
        fail(SemanticError::InvalidCall, expr.callee->range,
             "Only a global function or builtin can be called");
        return std::nullopt;
    }

    const std::string &callee_name = name->name.name;
    if (callee_name == "main") {
        fail(SemanticError::InvalidCall, name->name.range,
             "The entry-point function cannot be called explicitly");
        return std::nullopt;
    }
    if (callee_name == "read_line" || callee_name == "exit") {
        fail(SemanticError::UnsupportedFeature, name->name.range,
             "Builtin is not supported in this semantic stage");
        return std::nullopt;
    }

    enum class ResolvedKind { UserFunction, Print, Println, ReadInt };
    ResolvedKind kind = ResolvedKind::UserFunction;
    const Signature *signature = nullptr;

    if (callee_name == "print") {
        kind = ResolvedKind::Print;
    } else if (callee_name == "println") {
        kind = ResolvedKind::Println;
    } else if (callee_name == "read_int") {
        kind = ResolvedKind::ReadInt;
    } else {
        const auto found = functions_.find(callee_name);
        if (found == functions_.end()) {
            // A local name is known, but local values are not callable. Use
            // lookup_local so its slot annotation is preserved consistently.
            const auto local = lookup_local(name->name);
            if (local) {
                fail(SemanticError::InvalidCall, name->name.range,
                     "A local value cannot be called");
            }
            // lookup_local records UnknownName when no local binding exists.
            return std::nullopt;
        }
        signature = &found->second;
    }

    // Arguments are type-checked left to right before arity/type comparison.
    std::vector<SemanticType> argument_types;
    argument_types.reserve(expr.arguments.size());
    for (const auto &argument : expr.arguments) {
        if (!argument) {
            fail(SemanticError::InvalidCall, expr.callee->range,
                 "Call has an invalid argument");
            return std::nullopt;
        }
        const auto type = expression(*argument);
        if (!type)
            return std::nullopt;
        argument_types.push_back(*type);
    }

    SemanticType result_type = SemanticType::Void;
    switch (kind) {
    case ResolvedKind::Print:
    case ResolvedKind::Println:
        if (argument_types.size() != 1) {
            fail(SemanticError::InvalidCall, expr.callee->range,
                 "print and println require exactly one argument");
            return std::nullopt;
        }
        if (argument_types.front() != SemanticType::Int &&
            argument_types.front() != SemanticType::Bool) {
            fail(SemanticError::InvalidCall, expr.arguments.front()->range,
                 "print and println accept only int or bool");
            return std::nullopt;
        }
        break;

    case ResolvedKind::ReadInt:
        if (!argument_types.empty()) {
            fail(SemanticError::InvalidCall, expr.callee->range,
                 "read_int does not accept arguments");
            return std::nullopt;
        }
        result_type = SemanticType::Int;
        break;

    case ResolvedKind::UserFunction:
        if (argument_types.size() != signature->parameters.size()) {
            fail(SemanticError::InvalidCall, expr.callee->range,
                 "Function called with the wrong number of arguments");
            return std::nullopt;
        }
        for (std::size_t index = 0; index < argument_types.size(); ++index) {
            if (argument_types[index] != signature->parameters[index]) {
                fail(SemanticError::InvalidCall, expr.arguments[index]->range,
                     "Function argument has an incompatible type");
                return std::nullopt;
            }
        }
        result_type = signature->result;
        break;
    }

    switch (kind) {
    case ResolvedKind::Print:
        info_.calls.insert_or_assign(&expr, BuiltinFunction::Print);
        break;
    case ResolvedKind::Println:
        info_.calls.insert_or_assign(&expr, BuiltinFunction::Println);
        break;
    case ResolvedKind::ReadInt:
        info_.calls.insert_or_assign(&expr, BuiltinFunction::ReadInt);
        break;
    case ResolvedKind::UserFunction:
        info_.calls.insert_or_assign(&expr, signature->declaration);
        break;
    }

    return result_type;
}

} // namespace egg::detail
