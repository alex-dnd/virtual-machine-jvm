#ifndef EGG_SEMANTIC_H
#define EGG_SEMANTIC_H

#include "egg/ast.h"

#include <cstddef>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>

namespace egg {

// Классы сравниваются по объявлению, векторы — по типу элемента.
class SemanticType {
public:
    enum Primitive { Int, Bool, Void, Char };

    SemanticType(Primitive primitive) : value_(primitive) {}

    static SemanticType class_type(const ast::ClassDecl &declaration) {
        return SemanticType(&declaration);
    }

    static SemanticType vector_of(SemanticType element) {
        return SemanticType(std::make_shared<const SemanticType>(std::move(element)));
    }

    const ast::ClassDecl *class_decl() const {
        const auto *declaration = std::get_if<const ast::ClassDecl *>(&value_);
        return declaration ? *declaration : nullptr;
    }

    const SemanticType *element_type() const {
        const auto *element = std::get_if<std::shared_ptr<const SemanticType>>(&value_);
        return element ? element->get() : nullptr;
    }

    friend bool operator==(const SemanticType &lhs, const SemanticType &rhs) {
        if (lhs.value_ == rhs.value_)
            return true;
        const auto *left = lhs.element_type();
        const auto *right = rhs.element_type();
        return left && right && *left == *right;
    }

    friend bool operator!=(const SemanticType &lhs, const SemanticType &rhs) {
        return !(lhs == rhs);
    }

private:
    explicit SemanticType(const ast::ClassDecl *declaration) : value_(declaration) {}
    explicit SemanticType(std::shared_ptr<const SemanticType> element)
        : value_(std::move(element)) {}

    std::variant<Primitive, const ast::ClassDecl *, std::shared_ptr<const SemanticType>> value_;
};
enum class SemanticError {
    UnsupportedFeature, InvalidEntryPoint, DuplicateName, UnknownName,
    InvalidType, InvalidCall, InvalidTarget, InvalidControlFlow, IntegerOutOfRange
};

struct SemanticDiagnostic {
    SemanticError code;
    std::string source_name;
    SourceRange range;
    std::string message;
};

enum class BuiltinFunction {
    Print, Println, ReadInt, ReadLine, Exit,
    VectorEmpty, VectorPush, VectorPop, VectorRemove, VectorClear
};

// FunctionDecl обозначает функцию или метод, ClassDecl — вызов конструктора.
using CallTarget = std::variant<const ast::FunctionDecl *, BuiltinFunction, const ast::ClassDecl *>;

struct SemanticInfo {
    // Ключи и цели вызовов указывают в исходный AST. До окончания работы
    // с результатом владелец сохраняет дерево и не перемещает и не меняет узлы.
    std::unordered_map<const ast::Expr *, SemanticType> expression_types;
    // Включает имена параметров, объявления локальных и обращения к ним.
    // Нумерация слотов отдельная в каждой функции.
    std::unordered_map<const ast::Identifier *, std::size_t> local_slots;
    std::unordered_map<const ast::CallExpr *, CallTarget> calls;
    std::unordered_map<const ast::MemberExpr *, const ast::FieldDecl *> field_bindings;
    // Места хранения, включая this. Присваивание всему this запрещено.
    std::unordered_set<const ast::Expr *> places;
    // Целевой тип неявного преобразования результата выражения.
    std::unordered_map<const ast::Expr *, SemanticType::Primitive> implicit_conversions;
};

using SemanticResult = std::variant<SemanticInfo, SemanticDiagnostic>;

// Один независимый проход. Возвращает полные аннотации либо первую ошибку.
SemanticResult analyze(const ast::Program &program);
SemanticResult analyze(ast::Program &&) = delete;

} // namespace egg

#endif
