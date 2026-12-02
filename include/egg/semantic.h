#ifndef EGG_SEMANTIC_H
#define EGG_SEMANTIC_H

#include "egg/ast.h"

#include <cstddef>
#include <unordered_map>
#include <variant>

namespace egg {

// Первый этап семантики: глобальные функции, int, bool и void.
enum class SemanticType { Int, Bool, Void };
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

enum class BuiltinFunction { Print, Println, ReadInt };
using CallTarget = std::variant<const ast::FunctionDecl *, BuiltinFunction>;

struct SemanticInfo {
    // Ключи и цели вызовов указывают в исходный AST. До окончания работы
    // с результатом владелец сохраняет дерево и не перемещает и не меняет узлы.
    std::unordered_map<const ast::Expr *, SemanticType> expression_types;
    // Включает имена параметров, объявления локальных и обращения к ним.
    // Нумерация слотов отдельная в каждой функции.
    std::unordered_map<const ast::Identifier *, std::size_t> local_slots;
    std::unordered_map<const ast::CallExpr *, CallTarget> calls;
};

using SemanticResult = std::variant<SemanticInfo, SemanticDiagnostic>;

// Один независимый проход. Возвращает полные аннотации либо первую ошибку.
SemanticResult analyze(const ast::Program &program);
SemanticResult analyze(ast::Program &&) = delete;

} // namespace egg

#endif
