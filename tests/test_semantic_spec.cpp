// Спецификационные тесты этапа семантики (С5): сценарии из docs/semantic-test-plan.md.
#include "semantic_helpers.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <variant>

using egg::SemanticError;

namespace {

const std::string kSource = "test.egg";

test::Analyzed analyze_source(const std::string &source) {
    return test::analyze(source, kSource);
}

const egg::SemanticDiagnostic &require_error(const test::Analyzed &a, SemanticError code) {
    REQUIRE_FALSE(a.ok());
    REQUIRE(a.error().code == code);
    REQUIRE(a.error().source_name == kSource);
    return a.error();
}

void require_at(const egg::SemanticDiagnostic &d, std::size_t line, std::size_t column) {
    CHECK(d.range.begin.line == line);
    CHECK(d.range.begin.column == column);
}

} // namespace

TEST_CASE("Семантика: демонстрационный пример этапа", "[semantic][spec]") {
    const auto a = analyze_source(R"egg(fn main() {
    int x = next(41);
    println(x + 0);
}
fn next(int x) -> int {
    return x + 1;
}
)egg");
    REQUIRE(a.ok());
    const auto &info = a.info();

    // Две разрешённые цели в main: next(41) → next, println(...) → Println.
    const auto &program = a.program();
    const auto &main_fn = std::get<egg::ast::FunctionDecl>(program.declarations[0]);
    const auto &next_fn = std::get<egg::ast::FunctionDecl>(program.declarations[1]);

    const auto &decl = std::get<egg::ast::VariableDecl>(main_fn.body.statements[0]->value);
    const auto &next_call = std::get<egg::ast::CallExpr>(decl.initializer->value);
    REQUIRE(info.calls.count(&next_call) == 1);
    CHECK(std::get<const egg::ast::FunctionDecl *>(info.calls.at(&next_call)) == &next_fn);

    const auto &stmt = std::get<egg::ast::ExpressionStmt>(main_fn.body.statements[1]->value);
    const auto &println_call = std::get<egg::ast::CallExpr>(stmt.expression->value);
    REQUIRE(info.calls.count(&println_call) == 1);
    CHECK(std::get<egg::BuiltinFunction>(info.calls.at(&println_call)) ==
          egg::BuiltinFunction::Println);
    CHECK(info.calls.size() == 2);

    // Оба сложения имеют тип int.
    const auto &sum_main = *println_call.arguments[0];
    REQUIRE(std::holds_alternative<egg::ast::BinaryExpr>(sum_main.value));
    CHECK(info.expression_types.at(&sum_main) == egg::SemanticType::Int);
    const auto &ret = std::get<egg::ast::ReturnStmt>(next_fn.body.statements[0]->value);
    CHECK(info.expression_types.at(ret.value.get()) == egg::SemanticType::Int);

    // Все обращения к x (и в main, и в next) получают слот 0.
    CHECK(info.local_slots.at(&decl.name) == 0);
    CHECK(info.local_slots.at(&next_fn.parameters[0].name) == 0);
    const auto &x_main = std::get<egg::ast::NameExpr>(
        std::get<egg::ast::BinaryExpr>(sum_main.value).left->value);
    CHECK(info.local_slots.at(&x_main.name) == 0);
    const auto &x_next = std::get<egg::ast::NameExpr>(
        std::get<egg::ast::BinaryExpr>(ret.value->value).left->value);
    CHECK(info.local_slots.at(&x_next.name) == 0);
}

TEST_CASE("Семантика: next(true) даёт диагностику до исполнения", "[semantic][spec]") {
    const auto a = analyze_source(R"egg(fn main() {
    int x = next(true);
    println(x + 0);
}
fn next(int x) -> int {
    return x + 1;
}
)egg");
    // Несовпадение типа аргумента — ошибка вызова (С3); диапазон — аргумент true.
    require_at(require_error(a, SemanticError::InvalidCall), 2, 18);
}

TEST_CASE("Семантика: повторный analyze даёт тот же результат", "[semantic][spec]") {
    const auto parsed = test::parse(R"egg(fn f(int x) -> int {
    return x;
}
fn main() {
    int value = f(1);
    println(value);
}
)egg", kSource);
    const auto &program = std::get<egg::ast::Program>(parsed);

    const auto first = egg::analyze(program);
    const auto second = egg::analyze(program);
    const auto *a = std::get_if<egg::SemanticInfo>(&first);
    const auto *b = std::get_if<egg::SemanticInfo>(&second);
    REQUIRE(a != nullptr);
    REQUIRE(b != nullptr);
    CHECK(a->expression_types == b->expression_types);
    CHECK(a->local_slots == b->local_slots);
    CHECK(a->calls == b->calls);
}

TEST_CASE("Семантика: повторное объявление функции запрещено", "[semantic][spec]") {
    const auto a = analyze_source("fn f() {}\nfn f() {}\nfn main() {}\n");
    require_at(require_error(a, SemanticError::DuplicateName), 2, 4);
}

TEST_CASE("Семантика: вызов необъявленной функции запрещён", "[semantic][spec]") {
    const auto a = analyze_source("fn main() {\n    f();\n}\n");
    require_at(require_error(a, SemanticError::UnknownName), 2, 5);
}

TEST_CASE("Семантика: повторное объявление локальной переменной запрещено",
          "[semantic][spec]") {
    const auto a = analyze_source("fn main() {\n    int x = 1;\n    bool x = true;\n}\n");
    require_at(require_error(a, SemanticError::DuplicateName), 3, 10);
}

TEST_CASE("Семантика: переменная из внутреннего блока не видна снаружи",
          "[semantic][spec]") {
    const auto a = analyze_source(R"egg(fn main() {
    if (true) {
        bool y = true;
    }
    println(y);
}
)egg");
    require_at(require_error(a, SemanticError::UnknownName), 5, 13);
}

TEST_CASE("Семантика: использование переменной до объявления запрещено",
          "[semantic][spec]") {
    const auto a = analyze_source("fn main() {\n    println(x);\n    int x = 1;\n}\n");
    require_at(require_error(a, SemanticError::UnknownName), 2, 13);
}

TEST_CASE("Семантика: вызов с неверным типом аргумента запрещён", "[semantic][spec]") {
    const auto a = analyze_source("fn f(int x) {}\nfn main() {\n    f(true);\n}\n");
    require_at(require_error(a, SemanticError::InvalidCall), 3, 7);
}

TEST_CASE("Семантика: вызов с лишним аргументом запрещён", "[semantic][spec]") {
    const auto a = analyze_source("fn f(int x) {}\nfn main() {\n    f(1, 2);\n}\n");
    require_error(a, SemanticError::InvalidCall);
}

TEST_CASE("Семантика: вызов без обязательного аргумента запрещён", "[semantic][spec]") {
    const auto a = analyze_source("fn f(int x) {}\nfn main() {\n    f();\n}\n");
    require_error(a, SemanticError::InvalidCall);
}

TEST_CASE("Семантика: присваивание несовместимого типа запрещено", "[semantic][spec]") {
    const auto a = analyze_source("fn main() {\n    int x = 1;\n    x = true;\n}\n");
    require_at(require_error(a, SemanticError::InvalidType), 3, 9);
}

TEST_CASE("Семантика: присваивание литералу запрещено", "[semantic][spec]") {
    const auto a = analyze_source("fn main() {\n    1 = 2;\n}\n");
    require_at(require_error(a, SemanticError::InvalidTarget), 2, 5);
}

TEST_CASE("Семантика: break вне цикла запрещён", "[semantic][spec]") {
    const auto a = analyze_source("fn main() {\n    break;\n}\n");
    require_at(require_error(a, SemanticError::InvalidControlFlow), 2, 5);
}

TEST_CASE("Семантика: break внутри цикла разрешён", "[semantic][spec]") {
    CHECK(analyze_source("fn main() {\n    while (true) {\n        break;\n    }\n}\n").ok());
}

TEST_CASE("Семантика: код после return проверяется", "[semantic][spec]") {
    // Недостижимый код не ошибка, но проходит статическую проверку.
    CHECK(analyze_source(R"egg(fn f() -> int {
    return 1;
    println(2);
}
fn main() {
    println(f());
}
)egg").ok());

    const auto a = analyze_source(R"egg(fn f() -> int {
    return 1;
    println(true + 1);
}
fn main() {
    println(f());
}
)egg");
    require_error(a, SemanticError::InvalidType);
}

TEST_CASE("Семантика: условие while должно быть bool", "[semantic][spec]") {
    const auto a = analyze_source("fn main() {\n    while (1) {}\n}\n");
    require_at(require_error(a, SemanticError::InvalidType), 2, 12);
}

TEST_CASE("Семантика: class не поддерживается", "[semantic][spec]") {
    require_error(analyze_source("class C {}\nfn main() {}\n"), SemanticError::UnsupportedFeature);
}

TEST_CASE("Семантика: this не поддерживается", "[semantic][spec]") {
    require_error(analyze_source("fn main() {\n    println(this);\n}\n"),
                  SemanticError::UnsupportedFeature);
}

TEST_CASE("Семантика: char не поддерживается", "[semantic][spec]") {
    require_error(analyze_source("fn main() {\n    char c = 'a';\n}\n"),
                  SemanticError::UnsupportedFeature);
}

TEST_CASE("Семантика: строковые литералы не поддерживаются", "[semantic][spec]") {
    require_error(analyze_source("fn main() {\n    println(\"text\");\n}\n"),
                  SemanticError::UnsupportedFeature);
}

TEST_CASE("Семантика: векторы не поддерживаются", "[semantic][spec]") {
    require_error(analyze_source("fn main() {\n    vector<int> v = vector<int>[];\n}\n"),
                  SemanticError::UnsupportedFeature);
}

TEST_CASE("Семантика: read_line не поддерживается", "[semantic][spec]") {
    require_error(analyze_source("fn main() {\n    read_line();\n}\n"),
                  SemanticError::UnsupportedFeature);
}

TEST_CASE("Семантика: exit не поддерживается", "[semantic][spec]") {
    require_error(analyze_source("fn main() {\n    exit(\"bye\");\n}\n"),
                  SemanticError::UnsupportedFeature);
}
