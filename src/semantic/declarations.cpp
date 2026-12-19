#include "analyzer.h"

#include <string>
#include <utility>
#include <vector>

namespace egg::detail {

bool is_reserved_name(const std::string &name) {
    return name == "main" || name == "print" || name == "println" || name == "read_int" ||
           name == "read_line" || name == "exit";
}

} // namespace egg::detail

namespace egg {

SemanticResult analyze(const ast::Program &program) { return detail::Analyzer(program).run(); }

} // namespace egg

namespace egg::detail {

SemanticResult Analyzer::run() {
    if (!collect_signatures())
        return *error_;

    if (!check_field_types())
        return *error_;

    for (const auto &declaration : program_.declarations) {
        if (const auto *function = std::get_if<ast::FunctionDecl>(&declaration)) {
            if (!check_function(functions_.at(function->name.name)))
                return *error_;
            continue;
        }

        const auto &class_declaration = std::get<ast::ClassDecl>(declaration);
        const auto &class_info = classes_.at(class_declaration.name.name);
        for (const auto &member : class_declaration.members) {
            if (const auto *method = std::get_if<ast::FunctionDecl>(&member)) {
                if (!check_function(class_info.methods.at(method->name.name), &class_declaration))
                    return *error_;
            } else if (std::holds_alternative<ast::ConstructorDecl>(member)) {
                if (!check_constructor(class_info))
                    return *error_;
            }
        }
    }
    return std::move(info_);
}

bool Analyzer::fail(SemanticError code, SourceRange range, std::string message) {
    if (!error_)
        error_ = SemanticDiagnostic{code, program_.source_name, range, std::move(message)};
    return false;
}

std::optional<Signature> Analyzer::make_signature(const ast::FunctionDecl &function) {
    Signature signature{&function, {}, SemanticType::Void};
    for (const auto &parameter : function.parameters) {
        auto type = value_type(parameter.type);
        if (!type)
            return std::nullopt;
        signature.parameters.push_back(*type);
    }

    if (function.return_type) {
        if (const auto *result = std::get_if<ast::Type>(&*function.return_type)) {
            auto type = value_type(*result);
            if (!type)
                return std::nullopt;
            signature.result = *type;
        }
    }
    return signature;
}

bool Analyzer::collect_signatures() {
    // Типы в сигнатурах и полях могут ссылаться на классы, объявленные ниже.
    std::unordered_set<std::string> names;
    for (const auto &declaration : program_.declarations) {
        const auto *cls = std::get_if<ast::ClassDecl>(&declaration);
        const auto &name = cls ? cls->name : std::get<ast::FunctionDecl>(declaration).name;
        const bool entry_name = !cls && name.name == "main";
        if ((is_reserved_name(name.name) && !entry_name) || !names.insert(name.name).second) {
            return fail(SemanticError::DuplicateName, name.range,
                        "Name '" + name.name + "' is already declared or reserved");
        }
        if (cls)
            classes_.emplace(name.name, ClassInfo{cls, {}, {}, nullptr, {}});
    }

    for (const auto &declaration : program_.declarations) {
        if (const auto *function = std::get_if<ast::FunctionDecl>(&declaration)) {
            const auto &name = function->name;
            auto signature = make_signature(*function);
            if (!signature)
                return false;
            if (name.name == "main" &&
                (!signature->parameters.empty() || signature->result != SemanticType::Void)) {
                return fail(SemanticError::InvalidEntryPoint, name.range,
                            "Entry point must be 'fn main()' without parameters and result");
            }
            functions_.emplace(name.name, std::move(*signature));
        }
    }

    if (functions_.find("main") == functions_.end())
        return fail(SemanticError::InvalidEntryPoint, program_.range,
                    "Program must declare 'fn main()'");

    for (const auto &declaration : program_.declarations) {
        if (const auto *cls = std::get_if<ast::ClassDecl>(&declaration)) {
            if (!collect_class_members(classes_.at(cls->name.name)))
                return false;
        }
    }
    return true;
}

bool Analyzer::collect_class_members(ClassInfo &class_info) {
    const auto &class_declaration = *class_info.declaration;
    for (const auto &member : class_declaration.members) {
        if (const auto *field = std::get_if<ast::FieldDecl>(&member)) {
            if (is_reserved_name(field->name.name) || class_info.fields.count(field->name.name) ||
                class_info.methods.count(field->name.name)) {
                return fail(SemanticError::DuplicateName, field->name.range,
                            "Class member '" + field->name.name + "' is already declared or reserved");
            }
            auto type = value_type(field->type);
            if (!type)
                return false;
            class_info.fields.emplace(field->name.name, FieldInfo{field, *type});
        } else if (const auto *method = std::get_if<ast::FunctionDecl>(&member)) {
            if (is_reserved_name(method->name.name) || class_info.fields.count(method->name.name) ||
                class_info.methods.count(method->name.name)) {
                return fail(SemanticError::DuplicateName, method->name.range,
                            "Class member '" + method->name.name + "' is already declared or reserved");
            }
            auto signature = make_signature(*method);
            if (!signature)
                return false;
            class_info.methods.emplace(method->name.name, std::move(*signature));
        } else {
            const auto &constructor = std::get<ast::ConstructorDecl>(member);
            if (class_info.constructor) {
                return fail(SemanticError::DuplicateName, constructor.range,
                            "Class has more than one constructor");
            }
            class_info.constructor = &constructor;
            for (const auto &parameter : constructor.parameters) {
                auto type = value_type(parameter.type);
                if (!type)
                    return false;
                class_info.constructor_parameters.push_back(*type);
            }
        }
    }
    return true;
}

bool Analyzer::check_field_types() {
    enum class VisitState { Visiting, Complete };
    std::unordered_map<const ast::ClassDecl *, VisitState> states;
    const auto visit = [&](auto &&self, const ast::ClassDecl *declaration, SourceRange range) -> bool {
        const auto state = states.find(declaration);
        if (state != states.end()) {
            if (state->second == VisitState::Visiting)
                return fail(SemanticError::InvalidType, range,
                            "Class contains a recursive by-value field");
            return true;
        }
        states.emplace(declaration, VisitState::Visiting);
        const auto &fields = classes_.at(declaration->name.name).fields;
        for (const auto &member : declaration->members) {
            const auto *field = std::get_if<ast::FieldDecl>(&member);
            if (!field)
                continue;
            const auto &type = fields.at(field->name.name).type;
            if (const auto *nested = type.class_decl()) {
                if (!self(self, nested, field->type.range) ||
                    !require_default(type, field->type.range))
                    return false;
            }
        }
        states[declaration] = VisitState::Complete;
        return true;
    };

    for (const auto &declaration : program_.declarations) {
        if (const auto *cls = std::get_if<ast::ClassDecl>(&declaration)) {
            if (!visit(visit, cls, cls->name.range))
                return false;
        }
    }
    return true;
}

bool Analyzer::require_default(SemanticType type, SourceRange range) {
    const auto *class_declaration = type.class_decl();
    if (!class_declaration)
        return true;

    const auto &info = classes_.at(class_declaration->name.name);
    if (info.constructor && !info.constructor_parameters.empty())
        return fail(SemanticError::InvalidType, range,
                    "Class '" + class_declaration->name.name + "' requires a constructor without arguments");
    return true;
}

std::optional<SemanticType> Analyzer::value_type(const ast::Type &type) {
    if (const auto *primitive = std::get_if<ast::PrimitiveType>(&type.value)) {
        switch (*primitive) {
        case ast::PrimitiveType::Int:
            return SemanticType::Int;
        case ast::PrimitiveType::Bool:
            return SemanticType::Bool;
        case ast::PrimitiveType::Char:
            return SemanticType::Char;
        }
    }

    if (const auto *name = std::get_if<ast::Identifier>(&type.value)) {
        const auto found = classes_.find(name->name);
        if (found == classes_.end()) {
            fail(SemanticError::InvalidType, name->range,
                 "Unknown class type '" + name->name + "'");
            return std::nullopt;
        }
        return SemanticType::class_type(*found->second.declaration);
    }

    const auto &vector_type = std::get<ast::VectorType>(type.value);
    if (!vector_type.element) {
        fail(SemanticError::InvalidType, type.range, "Vector type has no element type");
        return std::nullopt;
    }
    auto element = value_type(*vector_type.element);
    if (!element)
        return std::nullopt;
    if (*element == SemanticType::Void) {
        fail(SemanticError::InvalidType, type.range, "Vector element type cannot be void");
        return std::nullopt;
    }
    return SemanticType::vector_of(*element);
}

} // namespace egg::detail
