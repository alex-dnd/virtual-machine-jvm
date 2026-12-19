#include "analyzer.h"

#include <cstdint>
#include <limits>
#include <type_traits>

namespace egg::detail {

bool Analyzer::convert(const ast::Expr &expr, const SemanticType &actual,
                       const SemanticType &target, ConversionContext context) {
    if (actual == target)
        return true;
    if (actual == SemanticType::Char && target == SemanticType::Int) {
        info_.implicit_conversions.insert_or_assign(&expr, SemanticType::Int);
        return true;
    }
    if (context == ConversionContext::Storage &&
        actual == SemanticType::Int && target == SemanticType::Char) {
        info_.implicit_conversions.insert_or_assign(&expr, SemanticType::Char);
        return true;
    }
    return false;
}

std::optional<SemanticType> Analyzer::expression(const ast::Expr &expr) {
    const auto annotate = [this, &expr](SemanticType type) {
        info_.expression_types.insert_or_assign(&expr, type);
        return std::optional<SemanticType>{std::move(type)};
    };

    const auto invalid_type = [this](SourceRange range) {
        fail(SemanticError::InvalidType, range, "Invalid operand types");
        return std::optional<SemanticType>{};
    };

    const auto integer_fits = [this](const ast::IntegerLiteral &literal,
                                     std::uint64_t limit,
                                     SourceRange range) {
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
            } else if constexpr (std::is_same_v<Node, ast::CharacterLiteral>) {
                return annotate(SemanticType::Char);
            } else if constexpr (std::is_same_v<Node, ast::TextLiteral>) {
                return annotate(SemanticType::vector_of(SemanticType::Char));
            } else if constexpr (std::is_same_v<Node, ast::NameExpr>) {
                const auto binding = lookup_local(node.name);
                if (!binding)
                    return std::nullopt;
                info_.places.insert(&expr);
                return annotate(binding->type);
            } else if constexpr (std::is_same_v<Node, ast::ThisExpr>) {
                if (!current_class_) {
                    fail(SemanticError::InvalidControlFlow, expr.range,
                         "'this' is only available in a method or constructor");
                    return std::nullopt;
                }
                info_.places.insert(&expr);
                return annotate(SemanticType::class_type(*current_class_));
            } else if constexpr (std::is_same_v<Node, ast::ParenthesizedExpr>) {
                if (!node.expression) {
                    fail(SemanticError::InvalidType, expr.range,
                         "Parenthesized expression is empty");
                    return std::nullopt;
                }
                const auto type = expression(*node.expression);
                if (!type)
                    return std::nullopt;
                if (info_.places.count(node.expression.get()) != 0)
                    info_.places.insert(&expr);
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
                                          node.operand->range))
                            return std::nullopt;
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
                    convert(*node.operand, *operand_type, SemanticType::Int))
                    return annotate(SemanticType::Int);
                if (node.op == ast::UnaryOp::LogicalNot &&
                    *operand_type == SemanticType::Bool)
                    return annotate(SemanticType::Bool);
                return invalid_type(node.operator_range);
            } else if constexpr (std::is_same_v<Node, ast::BinaryExpr>) {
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
                    if (convert(*node.left, *left_type, SemanticType::Int) &&
                        convert(*node.right, *right_type, SemanticType::Int))
                        return annotate(SemanticType::Int);
                    return invalid_type(node.operator_range);

                case ast::BinaryOp::Less:
                case ast::BinaryOp::LessEqual:
                case ast::BinaryOp::Greater:
                case ast::BinaryOp::GreaterEqual:
                    if ((*left_type == SemanticType::Char && *right_type == SemanticType::Char) ||
                        (convert(*node.left, *left_type, SemanticType::Int) &&
                         convert(*node.right, *right_type, SemanticType::Int)))
                        return annotate(SemanticType::Bool);
                    return invalid_type(node.operator_range);

                case ast::BinaryOp::Equal:
                case ast::BinaryOp::NotEqual:
                    if ((*left_type == *right_type && *left_type != SemanticType::Void) ||
                        (convert(*node.left, *left_type, SemanticType::Int) &&
                         convert(*node.right, *right_type, SemanticType::Int)))
                        return annotate(SemanticType::Bool);
                    return invalid_type(node.operator_range);

                case ast::BinaryOp::LogicalAnd:
                case ast::BinaryOp::LogicalOr:
                    if (*left_type == SemanticType::Bool &&
                        *right_type == SemanticType::Bool)
                        return annotate(SemanticType::Bool);
                    return invalid_type(node.operator_range);
                }
            } else if constexpr (std::is_same_v<Node, ast::CallExpr>) {
                const auto type = call(node);
                if (!type)
                    return std::nullopt;
                return annotate(*type);
            } else if constexpr (std::is_same_v<Node, ast::MemberExpr>) {
                if (!node.receiver) {
                    fail(SemanticError::InvalidTarget, expr.range,
                         "Member access has no receiver");
                    return std::nullopt;
                }
                const auto receiver_type = expression(*node.receiver);
                if (!receiver_type)
                    return std::nullopt;

                if (const auto *element_type = receiver_type->element_type()) {
                    if (node.member.name != "size") {
                        fail(SemanticError::InvalidCall, node.member.range,
                             "Vector member is not a field");
                        return std::nullopt;
                    }
                    return annotate(SemanticType::Int);
                }

                const auto *class_decl = receiver_type->class_decl();
                if (!class_decl) {
                    fail(SemanticError::InvalidTarget, node.member.range,
                         "Member access requires a class or vector receiver");
                    return std::nullopt;
                }
                const auto class_info = classes_.find(class_decl->name.name);
                if (class_info == classes_.end()) {
                    fail(SemanticError::InvalidType, node.member.range,
                         "Unknown class in member access");
                    return std::nullopt;
                }
                const auto field = class_info->second.fields.find(node.member.name);
                if (field == class_info->second.fields.end()) {
                    if (class_info->second.methods.count(node.member.name) != 0) {
                        fail(SemanticError::InvalidCall, node.member.range,
                             "Method name requires a call");
                    } else {
                        fail(SemanticError::UnknownName, node.member.range,
                             "Unknown class field");
                    }
                    return std::nullopt;
                }
                info_.field_bindings.insert_or_assign(&node, field->second.declaration);
                if (info_.places.count(node.receiver.get()) != 0)
                    info_.places.insert(&expr);
                return annotate(field->second.type);
            } else if constexpr (std::is_same_v<Node, ast::IndexExpr>) {
                const auto receiver_type = expression(*node.receiver);
                if (!receiver_type)
                    return std::nullopt;
                const auto index_type = expression(*node.index);
                if (!index_type)
                    return std::nullopt;
                if (!convert(*node.index, *index_type, SemanticType::Int)) {
                    fail(SemanticError::InvalidType, node.index->range,
                         "Vector index must have type int");
                    return std::nullopt;
                }
                const auto *element_type = receiver_type->element_type();
                if (!element_type) {
                    fail(SemanticError::InvalidTarget, node.receiver->range,
                         "Indexing requires a vector receiver");
                    return std::nullopt;
                }
                if (info_.places.count(node.receiver.get()) != 0)
                    info_.places.insert(&expr);
                return annotate(*element_type);
            } else if constexpr (std::is_same_v<Node, ast::VectorLiteral>) {
                auto element_type = value_type(node.element_type);
                if (!element_type)
                    return std::nullopt;
                for (const auto &element : node.elements) {
                    const auto actual_type = expression(*element);
                    if (!actual_type)
                        return std::nullopt;
                    if (!convert(*element, *actual_type, *element_type, ConversionContext::Storage)) {
                        fail(SemanticError::InvalidType, element->range,
                             "Vector element type does not match its declared type");
                        return std::nullopt;
                    }
                }
                return annotate(SemanticType::vector_of(*element_type));
            }

            return std::nullopt;
        },
        expr.value);
}

} // namespace egg::detail
