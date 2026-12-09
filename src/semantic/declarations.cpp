#include "analyzer.h"

#include <string>
#include <utility>

namespace egg {

SemanticResult analyze(const ast::Program &program) {
    return detail::Analyzer(program).run();
}

} // namespace egg

namespace egg::detail {

SemanticResult Analyzer::run() {
    if (!collect_signatures())
        return *error_;
    for (const auto &decl : program_.declarations) {
        const auto &fn = std::get<ast::FunctionDecl>(decl);
        if (!check_function(functions_.at(fn.name.name)))
            return *error_;
    }
    return std::move(info_);
}

bool Analyzer::fail(SemanticError code, SourceRange range, std::string message) {
    if (!error_)
        error_ = SemanticDiagnostic{code, program_.source_name, range, std::move(message)};
    return false;
}

namespace {

// Встроенные операции Egg. main разрешена только как точка входа.
bool is_reserved(const std::string &name) {
    return name == "print" || name == "println" || name == "read_int" ||
           name == "read_line" || name == "exit";
}

} // namespace

bool Analyzer::collect_signatures() {
    const ast::FunctionDecl *entry = nullptr;
    for (const auto &decl : program_.declarations) {
        if (const auto *cls = std::get_if<ast::ClassDecl>(&decl))
            return fail(SemanticError::UnsupportedFeature, cls->range,
                        "Classes are not supported yet");

        const auto &fn = std::get<ast::FunctionDecl>(decl);
        const auto &name = fn.name;
        if (is_reserved(name.name))
            return fail(SemanticError::DuplicateName, name.range,
                        "Name '" + name.name + "' is reserved for a builtin function");
        if (functions_.count(name.name) != 0)
            return fail(SemanticError::DuplicateName, name.range,
                        "Function '" + name.name + "' is already declared");

        Signature signature{&fn, {}, SemanticType::Void};
        for (const auto &parameter : fn.parameters) {
            auto type = value_type(parameter.type);
            if (!type)
                return false;
            signature.parameters.push_back(*type);
        }
        // Нет стрелки и явное -> void равнозначны.
        if (fn.return_type) {
            if (const auto *type = std::get_if<ast::Type>(&*fn.return_type)) {
                auto result = value_type(*type);
                if (!result)
                    return false;
                signature.result = *result;
            }
        }

        if (name.name == "main") {
            if (!signature.parameters.empty() || signature.result != SemanticType::Void)
                return fail(SemanticError::InvalidEntryPoint, name.range,
                            "Entry point must be 'fn main()' without parameters and result");
            entry = &fn;
        }
        functions_.emplace(name.name, std::move(signature));
    }

    if (!entry)
        return fail(SemanticError::InvalidEntryPoint, program_.range,
                    "Program must declare 'fn main()'");
    return true;
}

std::optional<SemanticType> Analyzer::value_type(const ast::Type &type) {
    if (const auto *primitive = std::get_if<ast::PrimitiveType>(&type.value)) {
        if (*primitive == ast::PrimitiveType::Int)
            return SemanticType::Int;
        if (*primitive == ast::PrimitiveType::Bool)
            return SemanticType::Bool;
        fail(SemanticError::UnsupportedFeature, type.range, "Type 'char' is not supported yet");
        return std::nullopt;
    }
    if (std::holds_alternative<ast::Identifier>(type.value)) {
        fail(SemanticError::UnsupportedFeature, type.range, "Class types are not supported yet");
        return std::nullopt;
    }
    fail(SemanticError::UnsupportedFeature, type.range, "Vector types are not supported yet");
    return std::nullopt;
}

} // namespace egg::detail
