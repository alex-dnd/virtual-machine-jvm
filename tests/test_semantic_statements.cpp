#include "semantic_helpers.h"

#include <catch2/catch_test_macros.hpp>

using egg::SemanticError;

namespace {

void require_error(const test::Analyzed &a, SemanticError code, std::size_t line,
                   std::size_t column) {
    REQUIRE_FALSE(a.ok());
    CHECK(a.error().code == code);
    CHECK(a.error().source_name == "<test>");
    CHECK(a.error().range.begin.line == line);
    CHECK(a.error().range.begin.column == column);
}

} // namespace

TEST_CASE("S4: обе ветви if с return закрывают функцию с результатом",
          "[semantic][statements]") {
    auto a = test::analyze(R"egg(fn sign(int x) -> int {
    if (x < 0) { return -1; } else { return 1; }
}
fn main() { println(sign(5)); }
)egg");
    CHECK(a.ok());
}

TEST_CASE("S4: цепочка else if закрывает функцию, только если закрывают все ветви",
          "[semantic][statements]") {
    auto ok = test::analyze(R"egg(fn f(int x) -> int {
    if (x < 0) { return -1; } else if (x == 0) { return 0; } else { return 1; }
}
fn main() { println(f(0)); }
)egg");
    CHECK(ok.ok());

    auto bad = test::analyze(R"egg(fn f(int x) -> int {
    if (x < 0) { return -1; } else if (x == 0) { return 0; }
}
fn main() { println(f(0)); }
)egg");
    require_error(bad, SemanticError::InvalidControlFlow, 1, 1);
}

TEST_CASE("S4: if без else оставляет достижимый конец", "[semantic][statements]") {
    auto a = test::analyze(R"egg(fn f(int x) -> int {
    if (x < 0) { return -1; }
}
fn main() { println(f(1)); }
)egg");
    require_error(a, SemanticError::InvalidControlFlow, 1, 1);
}

TEST_CASE("S4: цикл не доказывает завершение пути", "[semantic][statements]") {
    auto a = test::analyze(R"egg(fn f() -> int {
    while (true) { return 1; }
}
fn main() { println(f()); }
)egg");
    require_error(a, SemanticError::InvalidControlFlow, 1, 1);
}

TEST_CASE("S4: return без значения в int-функции", "[semantic][statements]") {
    auto a = test::analyze("fn f() -> int {\n    return;\n}\nfn main() { println(f()); }\n");
    require_error(a, SemanticError::InvalidType, 2, 5);
}

TEST_CASE("S4: return со значением в void-функции", "[semantic][statements]") {
    auto a = test::analyze("fn main() {\n    return 1;\n}\n");
    require_error(a, SemanticError::InvalidType, 2, 12);
}

TEST_CASE("S4: неверный тип return", "[semantic][statements]") {
    auto a = test::analyze("fn f() -> int {\n    return true;\n}\nfn main() { println(f()); }\n");
    require_error(a, SemanticError::InvalidType, 2, 12);
}

TEST_CASE("S4: break и continue вне цикла — InvalidControlFlow", "[semantic][statements]") {
    require_error(test::analyze("fn main() {\n    break;\n}\n"),
                  SemanticError::InvalidControlFlow, 2, 5);
    require_error(test::analyze("fn main() {\n    continue;\n}\n"),
                  SemanticError::InvalidControlFlow, 2, 5);
}

TEST_CASE("S4: break и continue внутри цикла допустимы", "[semantic][statements]") {
    auto a = test::analyze(R"egg(fn main() {
    int i = 0;
    while (i < 10) {
        i = i + 1;
        if (i == 3) { continue; }
        if (i == 5) { break; }
    }
}
)egg");
    CHECK(a.ok());
}

TEST_CASE("S4: 1 = 2; — InvalidTarget", "[semantic][statements]") {
    auto a = test::analyze("fn main() {\n    1 = 2;\n}\n");
    require_error(a, SemanticError::InvalidTarget, 2, 5);
}

TEST_CASE("S4: присваивание локальной в скобках и несовпадение типов",
          "[semantic][statements]") {
    auto ok = test::analyze("fn main() {\n    int x;\n    (x) = 5;\n    println(x);\n}\n");
    REQUIRE(ok.ok());

    auto bad = test::analyze("fn main() {\n    int x = 0;\n    x = true;\n}\n");
    require_error(bad, SemanticError::InvalidType, 3, 9);
}

TEST_CASE("S4: инициализатор другого типа — InvalidType", "[semantic][statements]") {
    auto a = test::analyze("fn main() {\n    bool b = 1;\n}\n");
    require_error(a, SemanticError::InvalidType, 2, 14);
}

TEST_CASE("S4: выражение-оператор — только вызов", "[semantic][statements]") {
    auto a = test::analyze("fn main() {\n    int x = 1;\n    x + 1;\n}\n");
    require_error(a, SemanticError::InvalidType, 3, 5);
}

TEST_CASE("S4: while (1) {} — InvalidType", "[semantic][statements]") {
    auto a = test::analyze("fn main() {\n    while (1) {}\n}\n");
    require_error(a, SemanticError::InvalidType, 2, 12);
}

TEST_CASE("S4: условие if должно быть bool", "[semantic][statements]") {
    auto a = test::analyze("fn main() {\n    if (0) {}\n}\n");
    require_error(a, SemanticError::InvalidType, 2, 9);
}

TEST_CASE("S4: ошибка типа после безусловного return обнаруживается",
          "[semantic][statements]") {
    auto a = test::analyze(R"egg(fn f() -> int {
    return 1;
    bool b = 2;
}
fn main() { println(f()); }
)egg");
    require_error(a, SemanticError::InvalidType, 3, 14);
}

TEST_CASE("S4: область блока закрывается, слоты не переиспользуются",
          "[semantic][statements]") {
    auto a = test::analyze(R"egg(fn main() {
    { int a = 1; println(a); }
    { int a = 2; println(a); }
}
)egg");
    REQUIRE(a.ok());
    // Два объявления a и два обращения: слоты 0 и 1, без переиспользования.
    std::size_t zero = 0, one = 0;
    for (const auto &entry : a.info().local_slots) {
        if (entry.second == 0) ++zero;
        if (entry.second == 1) ++one;
    }
    CHECK(zero == 2);
    CHECK(one == 2);
}
