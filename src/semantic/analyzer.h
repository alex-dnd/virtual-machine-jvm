#ifndef EGG_INTERNAL_ANALYZER_H
#define EGG_INTERNAL_ANALYZER_H

#include "egg/semantic.h"

#include <optional>

namespace egg::detail {

bool is_reserved_name(const std::string &name);

inline const ast::Expr &unparenthesized(const ast::Expr &expr) {
    const auto *node = &expr;
    while (const auto *paren = std::get_if<ast::ParenthesizedExpr>(&node->value))
        node = paren->expression.get();
    return *node;
}

struct LocalBinding {
    SemanticType type;
    std::size_t slot;
};

struct Signature {
    const ast::FunctionDecl *declaration;
    std::vector<SemanticType> parameters;
    SemanticType result;
};

struct FieldInfo {
    const ast::FieldDecl *declaration;
    SemanticType type;
};

struct ClassInfo {
    const ast::ClassDecl *declaration;
    std::unordered_map<std::string, FieldInfo> fields;
    std::unordered_map<std::string, Signature> methods;
    const ast::ConstructorDecl *constructor = nullptr;
    std::vector<SemanticType> constructor_parameters;
};

enum class Flow { FallsThrough, Stops };

class Analyzer {
public:
    explicit Analyzer(const ast::Program &program) : program_(program) {}
    SemanticResult run();

private:
    // declarations.cpp: таблица всех сигнатур строится до обхода тел.
    bool collect_signatures();
    std::optional<SemanticType> value_type(const ast::Type &type);
    std::optional<Signature> make_signature(const ast::FunctionDecl &function);
    bool collect_class_members(ClassInfo &cls);
    bool check_field_types();
    bool require_default(SemanticType type, SourceRange range);
    bool fail(SemanticError code, SourceRange range, std::string message);

    // scopes.cpp: кадр компилятора одной функции и стек областей.
    bool check_function(const Signature &function, const ast::ClassDecl *owner = nullptr);
    bool check_constructor(const ClassInfo &cls);
    bool check_body(const std::vector<ast::Parameter> &parameters,
                    const std::vector<SemanticType> &parameter_types,
                    SemanticType result, const ast::Block &body, SourceRange range,
                    const ast::ClassDecl *owner);
    bool declare_local(const ast::Identifier &name, SemanticType type);
    std::optional<LocalBinding> lookup_local(const ast::Identifier &name);

    // expressions.cpp: тип и аннотации каждого вычисляемого выражения.
    enum class ConversionContext { Value, Storage };
    std::optional<SemanticType> expression(const ast::Expr &expr);
    std::optional<SemanticType> call(const ast::CallExpr &expr);
    bool convert(const ast::Expr &expr, const SemanticType &actual, const SemanticType &target,
                 ConversionContext context = ConversionContext::Value);

    // statements.cpp: nullopt = ошибка, Stops = нет перехода к следующему оператору.
    std::optional<Flow> block(const ast::Block &body);
    std::optional<Flow> statement(const ast::Stmt &stmt);
    std::optional<Flow> branch(const ast::IfStmt &stmt);

    const ast::Program &program_;
    SemanticInfo info_;
    std::optional<SemanticDiagnostic> error_;
    std::unordered_map<std::string, Signature> functions_;
    std::unordered_map<std::string, ClassInfo> classes_;
    std::vector<std::unordered_map<std::string, LocalBinding>> scopes_;
    std::size_t next_slot_ = 0;
    std::size_t loop_depth_ = 0;
    SemanticType return_type_ = SemanticType::Void;
    const ast::ClassDecl *current_class_ = nullptr;
};

} // namespace egg::detail

#endif
