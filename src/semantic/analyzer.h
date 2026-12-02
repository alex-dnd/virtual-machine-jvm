#ifndef EGG_INTERNAL_ANALYZER_H
#define EGG_INTERNAL_ANALYZER_H

#include "egg/semantic.h"

namespace egg::detail {

struct LocalBinding {
    SemanticType type;
    std::size_t slot;
};

struct Signature {
    const ast::FunctionDecl *declaration;
    std::vector<SemanticType> parameters;
    SemanticType result;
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
    bool fail(SemanticError code, SourceRange range, std::string message);

    // scopes.cpp: кадр компилятора одной функции и стек областей.
    bool check_function(const Signature &function);
    bool declare_local(const ast::Identifier &name, SemanticType type);
    std::optional<LocalBinding> lookup_local(const ast::Identifier &name);

    // expressions.cpp: тип и аннотации каждого вычисляемого выражения.
    std::optional<SemanticType> expression(const ast::Expr &expr);
    std::optional<SemanticType> call(const ast::CallExpr &expr);

    // statements.cpp: nullopt = ошибка, Stops = нет перехода к следующему оператору.
    std::optional<Flow> block(const ast::Block &body);
    std::optional<Flow> statement(const ast::Stmt &stmt);
    std::optional<Flow> branch(const ast::IfStmt &stmt);

    const ast::Program &program_;
    SemanticInfo info_;
    std::optional<SemanticDiagnostic> error_;
    std::unordered_map<std::string, Signature> functions_;
    std::vector<std::unordered_map<std::string, LocalBinding>> scopes_;
    std::size_t next_slot_ = 0;
    std::size_t loop_depth_ = 0;
    SemanticType return_type_ = SemanticType::Void;
};

} // namespace egg::detail

#endif
