#include "analyzer.h"

namespace egg::detail {

bool Analyzer::declare_local(const ast::Identifier &name, SemanticType type) {
    for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
        if (scope->count(name.name) != 0)
            return fail(SemanticError::DuplicateName, name.range,
                        "Local name is already declared in an active scope");
    }

    if (functions_.count(name.name) != 0 || classes_.count(name.name) != 0 ||
        is_reserved_name(name.name)) {
        return fail(SemanticError::DuplicateName, name.range,
                    "Local name conflicts with a global or reserved name");
    }

    if (scopes_.empty())
        return fail(SemanticError::InvalidControlFlow, name.range,
                    "Local declaration outside a function");

    const auto slot = next_slot_++;
    scopes_.back().emplace(name.name, LocalBinding{std::move(type), slot});
    info_.local_slots.insert_or_assign(&name, slot);
    return true;
}

std::optional<LocalBinding> Analyzer::lookup_local(const ast::Identifier &name) {
    for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
        const auto found = scope->find(name.name);
        if (found != scope->end()) {
            info_.local_slots.insert_or_assign(&name, found->second.slot);
            return found->second;
        }
    }

    fail(SemanticError::UnknownName, name.range, "Unknown local name");
    return std::nullopt;
}

bool Analyzer::check_function(const Signature &function, const ast::ClassDecl *owner) {
    return check_body(function.declaration->parameters, function.parameters,
                      function.result, function.declaration->body,
                      function.declaration->range, owner);
}

bool Analyzer::check_constructor(const ClassInfo &cls) {
    if (!cls.constructor)
        return true;
    return check_body(cls.constructor->parameters, cls.constructor_parameters,
                      SemanticType::Void, cls.constructor->body,
                      cls.constructor->range, cls.declaration);
}

bool Analyzer::check_body(const std::vector<ast::Parameter> &parameters,
                          const std::vector<SemanticType> &parameter_types,
                          SemanticType result, const ast::Block &body,
                          SourceRange range, const ast::ClassDecl *owner) {
    if (parameters.size() != parameter_types.size())
        return fail(SemanticError::InvalidControlFlow, range,
                    "Function parameter metadata is inconsistent");

    scopes_.clear();
    scopes_.emplace_back();
    next_slot_ = 0;
    loop_depth_ = 0;
    return_type_ = result;
    current_class_ = owner;

    for (std::size_t index = 0; index < parameters.size(); ++index) {
        if (!declare_local(parameters[index].name, parameter_types[index]))
            return false;
    }

    const auto flow = block(body);
    if (!flow)
        return false;
    if (result != SemanticType::Void && *flow == Flow::FallsThrough)
        return fail(SemanticError::InvalidControlFlow, range,
                    "Function with a result can reach the end without returning");

    current_class_ = nullptr;
    scopes_.clear();
    return true;
}

} // namespace egg::detail
