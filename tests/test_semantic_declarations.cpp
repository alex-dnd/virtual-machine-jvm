#include "semantic_helpers.h"

#include <catch2/catch_test_macros.hpp>

#include <string>

using egg::SemanticError;

namespace {

// Проверяет код, имя источника и начало диапазона ошибки (строка, столбец с 1).
void require_error(const test::Analyzed &a, SemanticError code, std::size_t line,
                   std::size_t column) {
    REQUIRE_FALSE(a.ok());
    const auto &e = a.error();
    CHECK(e.code == code);
    CHECK(e.source_name == "<test>");
    CHECK(e.range.begin.line == line);
    CHECK(e.range.begin.column == column);
}

} // namespace

TEST_CASE("S1: пустой файл — InvalidEntryPoint с диапазоном программы",
          "[semantic][declarations]") {
    auto a = test::analyze("");
    REQUIRE_FALSE(a.ok());
    CHECK(a.error().code == SemanticError::InvalidEntryPoint);
    CHECK(a.error().source_name == "<test>");
    CHECK(a.error().range.begin.byte_offset == a.program().range.begin.byte_offset);
    CHECK(a.error().range.end.byte_offset == a.program().range.end.byte_offset);
}

TEST_CASE("S1: программа без main — InvalidEntryPoint с диапазоном программы",
          "[semantic][declarations]") {
    auto a = test::analyze("fn f() {}\n");
    REQUIRE_FALSE(a.ok());
    CHECK(a.error().code == SemanticError::InvalidEntryPoint);
    CHECK(a.error().range.begin.byte_offset == a.program().range.begin.byte_offset);
    CHECK(a.error().range.end.byte_offset == a.program().range.end.byte_offset);
}

TEST_CASE("S1: две одноимённые функции — DuplicateName на втором имени",
          "[semantic][declarations]") {
    auto a = test::analyze("fn main() {}\nfn f() {}\nfn f(int x) -> int { return x; }\n");
    require_error(a, SemanticError::DuplicateName, 3, 4);
}

TEST_CASE("S1: вторая main — DuplicateName", "[semantic][declarations]") {
    auto a = test::analyze("fn main() {}\nfn main() {}\n");
    require_error(a, SemanticError::DuplicateName, 2, 4);
}

TEST_CASE("S1: main с параметром — InvalidEntryPoint", "[semantic][declarations]") {
    auto a = test::analyze("fn main(int x) {}\n");
    require_error(a, SemanticError::InvalidEntryPoint, 1, 4);
}

TEST_CASE("S1: main с результатом int — InvalidEntryPoint", "[semantic][declarations]") {
    auto a = test::analyze("fn main() -> int { return 0; }\n");
    require_error(a, SemanticError::InvalidEntryPoint, 1, 4);
}

TEST_CASE("S1: class C {} — UnsupportedFeature до проверки тел",
          "[semantic][declarations]") {
    auto a = test::analyze("fn main() {}\nclass C {}\n");
    require_error(a, SemanticError::UnsupportedFeature, 2, 1);
}

TEST_CASE("S1: зарезервированные имена встроенных операций",
          "[semantic][declarations]") {
    for (const std::string name : {"print", "println", "read_int", "read_line", "exit"}) {
        INFO(name);
        auto a = test::analyze("fn main() {}\nfn " + name + "() {}\n");
        require_error(a, SemanticError::DuplicateName, 2, 4);
    }
}

TEST_CASE("S1: неподдержанные типы в сигнатуре — UnsupportedFeature",
          "[semantic][declarations]") {
    SECTION("char в параметре") {
        auto a = test::analyze("fn main() {}\nfn f(char c) {}\n");
        require_error(a, SemanticError::UnsupportedFeature, 2, 6);
    }
    SECTION("vector в результате") {
        auto a = test::analyze("fn main() {}\nfn f() -> vector<int> { return vector<int>[]; }\n");
        require_error(a, SemanticError::UnsupportedFeature, 2, 11);
    }
    SECTION("имя класса в параметре") {
        auto a = test::analyze("fn main() {}\nfn f(Point p) {}\n");
        require_error(a, SemanticError::UnsupportedFeature, 2, 6);
    }
}

// Сквозные проверки: требуют реализации S2–S4, до интеграции падают на их TODO.
TEST_CASE("S1: main с явным -> void и вызов вперёд", "[semantic][declarations][!mayfail]") {
    auto a = test::analyze("fn main() -> void { f(); }\nfn f() {}\n");
    CHECK(a.ok());
}

TEST_CASE("S1: пример из docs/semantic-stage.md проходит",
          "[semantic][declarations][!mayfail]") {
    auto a = test::analyze(R"egg(fn main() {
    int x = next(41);
    println(x + 0);
}
fn next(int x) -> int {
    return x + 1;
}
)egg");
    CHECK(a.ok());
}

TEST_CASE("S1: взаимная рекурсия", "[semantic][declarations][!mayfail]") {
    auto a = test::analyze(R"egg(fn is_even(int n) -> bool {
    if (n == 0) { return true; }
    return is_odd(n - 1);
}
fn is_odd(int n) -> bool {
    if (n == 0) { return false; }
    return is_even(n - 1);
}
fn main() { println(is_even(10)); }
)egg");
    CHECK(a.ok());
}
