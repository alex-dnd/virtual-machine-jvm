#ifndef EGG_INTERNAL_BYTECODE_GENERATOR_H
#define EGG_INTERNAL_BYTECODE_GENERATOR_H

#include "egg/bytecode.h"
#include "egg/semantic.h"

#include <limits>
#include <stdexcept>

namespace egg::bytecode::detail {

inline Id narrow(std::size_t value) {
    if (value > std::numeric_limits<Id>::max())
        throw std::length_error("Value exceeds the .boiled v1 format limit");
    return static_cast<Id>(value);
}

class Generator {
public:
    Generator(const ast::Program &program, const SemanticInfo &info)
        : program_(program), info_(info) {}

    Module run();

private:
    struct Body {
        const std::vector<ast::Parameter> &parameters;
        const ast::Block &block;
    };

    struct Loop {
        Id condition;
        std::size_t scope_depth;
        std::vector<Id> breaks;
    };

    void declare_classes();
    void declare_functions();
    Id declare_function(const std::string &name, FunctionKind kind, Id owner, Id result,
                        const std::vector<ast::Parameter> &parameters, const ast::Block &body);
    void generate_body(const Body &body);

    Id string_id(const std::string &value);
    Id vector_type(Id element);
    Id type_id(const ast::Type &type);
    Id type_id(const SemanticType &type);
    Id type_of(const ast::Expr &expr);
    Id constant(Constant value);
    Id allocate_slot(Id type);
    Id declare_slot(const ast::Identifier &name, Id type);
    Id slot(const ast::Identifier &name) const;

    Function &function() { return module_.functions.at(function_id_); }
    Id pc() { return narrow(function().code.size()); }
    Id emit(Opcode opcode, SourceRange range, Id operand = 0, Id second_operand = 0);
    void patch(Id instruction, Id target);

    bool block(const ast::Block &node);
    bool statement(const ast::Stmt &stmt);
    bool branch(const ast::IfStmt &node);
    void loop(const ast::WhileStmt &node, SourceRange range);
    void end_scopes(std::size_t keep, SourceRange range);

    void value(const ast::Expr &expr);
    void place(const ast::Expr &expr);
    std::optional<Id> receiver(const ast::Expr &expr);
    void release_receiver(std::optional<Id> temporary, SourceRange range);
    void binary(const ast::BinaryExpr &node);
    void call(const ast::CallExpr &node, SourceRange range);

    const ast::Program &program_;
    const SemanticInfo &info_;
    Module module_;
    std::vector<Body> bodies_;
    std::unordered_map<std::string, Id> strings_;
    std::unordered_map<std::string, Id> class_names_;
    std::unordered_map<const ast::ClassDecl *, Id> classes_;
    std::unordered_map<const ast::FieldDecl *, Id> fields_;
    std::unordered_map<const ast::FunctionDecl *, Id> functions_;
    std::unordered_map<Id, Id> vector_types_;
    std::unordered_map<std::size_t, Id> slots_;
    std::vector<std::vector<Id>> scopes_;
    std::vector<Loop> loops_;
    Id function_id_ = 0;
    Id source_ = 0;
};

} // namespace egg::bytecode::detail

#endif
