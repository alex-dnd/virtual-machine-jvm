#include "analyzer.h"

namespace egg::detail {

std::optional<SemanticType> Analyzer::call(const ast::CallExpr &expr) {
    const auto invalid_call = [this](SourceRange range, const char *message) {
        fail(SemanticError::InvalidCall, range, message);
        return std::optional<SemanticType>{};
    };

    if (!expr.callee)
        return invalid_call({}, "Call has no callee");
    const auto &callee = unparenthesized(*expr.callee);

    const auto resolve = [this, &expr](CallTarget target, SemanticType result) {
        info_.calls.insert_or_assign(&expr, target);
        return std::optional<SemanticType>{std::move(result)};
    };

    const auto invoke = [this, &expr, &resolve, &invalid_call](
                            const std::vector<SemanticType> &parameters,
                            CallTarget target, SemanticType result, SourceRange range,
                            ConversionContext context = ConversionContext::Value)
        -> std::optional<SemanticType> {
        if (expr.arguments.size() != parameters.size())
            return invalid_call(range, "Wrong number of arguments");
        for (std::size_t index = 0; index < parameters.size(); ++index) {
            const auto &argument = expr.arguments[index];
            const auto actual = expression(*argument);
            if (!actual)
                return std::nullopt;
            if (!convert(*argument, *actual, parameters[index], context))
                return invalid_call(argument->range, "Argument has an incompatible type");
        }
        return resolve(target, std::move(result));
    };

    if (const auto *name = std::get_if<ast::NameExpr>(&callee.value)) {
        const auto &identifier = name->name;
        const auto &spelling = identifier.name;
        if (spelling == "main")
            return invalid_call(identifier.range, "The entry-point function cannot be called explicitly");

        if (spelling == "print" || spelling == "println") {
            if (expr.arguments.size() != 1)
                return invalid_call(identifier.range, "print and println require exactly one argument");
            const auto &argument = *expr.arguments.front();
            const auto type = expression(argument);
            if (!type)
                return std::nullopt;
            const auto *element = type->element_type();
            if (*type != SemanticType::Int && *type != SemanticType::Bool &&
                *type != SemanticType::Char && (!element || *element != SemanticType::Char))
                return invalid_call(argument.range, "print and println accept int, bool, char or vector<char>");
            const auto target = spelling == "print" ? BuiltinFunction::Print : BuiltinFunction::Println;
            return resolve(target, SemanticType::Void);
        }

        if (spelling == "read_int")
            return invoke({}, BuiltinFunction::ReadInt, SemanticType::Int, identifier.range);
        if (spelling == "read_line")
            return invoke({}, BuiltinFunction::ReadLine, SemanticType::vector_of(SemanticType::Char),
                          identifier.range);
        if (spelling == "exit") {
            if (expr.arguments.size() != 1)
                return invalid_call(identifier.range, "exit requires exactly one text literal");
            if (!std::holds_alternative<ast::TextLiteral>(expr.arguments.front()->value))
                return invalid_call(expr.arguments.front()->range, "exit requires a text literal");
            return invoke({SemanticType::vector_of(SemanticType::Char)}, BuiltinFunction::Exit,
                          SemanticType::Void, identifier.range);
        }

        const auto function = functions_.find(spelling);
        if (function != functions_.end()) {
            const auto &signature = function->second;
            return invoke(signature.parameters, signature.declaration, signature.result, callee.range);
        }

        const auto cls = classes_.find(spelling);
        if (cls != classes_.end()) {
            const auto &info = cls->second;
            return invoke(info.constructor_parameters, info.declaration,
                          SemanticType::class_type(*info.declaration), callee.range);
        }

        if (lookup_local(identifier))
            return invalid_call(identifier.range, "A local value cannot be called");
        return std::nullopt;
    }

    if (const auto *member = std::get_if<ast::MemberExpr>(&callee.value)) {
        const auto receiver = expression(*member->receiver);
        if (!receiver)
            return std::nullopt;
        const auto &name = member->member.name;
        const auto range = member->member.range;
        if (const auto *cls = receiver->class_decl()) {
            const auto &info = classes_.at(cls->name.name);
            const auto method = info.methods.find(name);
            if (method != info.methods.end()) {
                const auto &signature = method->second;
                return invoke(signature.parameters, signature.declaration, signature.result, range);
            }
            if (info.fields.count(name) != 0)
                return invalid_call(range, "A field cannot be called");
            fail(SemanticError::UnknownName, range, "Unknown class method '" + name + "'");
            return std::nullopt;
        }
        if (const auto *element = receiver->element_type()) {
            if (name == "empty")
                return invoke({}, BuiltinFunction::VectorEmpty, SemanticType::Bool, range);
            if (name == "push")
                return invoke({*element}, BuiltinFunction::VectorPush, SemanticType::Void,
                              range, ConversionContext::Storage);
            if (name == "pop")
                return invoke({}, BuiltinFunction::VectorPop, *element, range);
            if (name == "remove")
                return invoke({SemanticType::Int}, BuiltinFunction::VectorRemove, *element, range);
            if (name == "clear")
                return invoke({}, BuiltinFunction::VectorClear, SemanticType::Void, range);
            if (name == "size")
                return invalid_call(range, "Vector size is a property");
            fail(SemanticError::UnknownName, range, "Unknown vector method '" + name + "'");
            return std::nullopt;
        }
        return invalid_call(range, "Method call requires a class or vector receiver");
    }

    if (!expression(*expr.callee))
        return std::nullopt;
    return invalid_call(expr.callee->range, "Only functions, classes and methods can be called");
}

} // namespace egg::detail
