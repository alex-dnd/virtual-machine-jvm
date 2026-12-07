#include <catch2/catch_test_macros.hpp>

#include <egg/lexer.h>
#include <egg/parser.h>
#include <egg/semantic.h>

#include <string>

namespace {

struct Analyzed {
    const egg::SemanticInfo* info = nullptr;
    const egg::SemanticDiagnostic* diagnostic = nullptr;
};

Analyzed analyze_source(const std::string& source) {
    egg::Lexer lexer(source, "test.egg");
    const egg::LexResult lexed = lexer.tokenize();

    REQUIRE_FALSE(lexed.error.has_value());
    egg::Parser parser(lexed.tokens, "test.egg");
    const egg::ParseResult parsed = parser.parse();

    const egg::ast::Program* program = std::get_if<egg::ast::Program>(&parsed);
    REQUIRE(program != nullptr);

    const egg::SemanticResult result = egg::analyze(*program);

    Analyzed analyzed;
    analyzed.info = std::get_if<egg::SemanticInfo>(&result);
    analyzed.diagnostic = std::get_if<egg::SemanticDiagnostic>(&result);

    REQUIRE((analyzed.info != nullptr) != (analyzed.diagnostic != nullptr));
    return analyzed;
}

const egg::SemanticDiagnostic& require_error(
    const Analyzed& analyzed,
    egg::SemanticError code
) {
    REQUIRE(analyzed.info == nullptr);
    REQUIRE(analyzed.diagnostic != nullptr);
    REQUIRE(analyzed.diagnostic->code == code);
    REQUIRE(analyzed.diagnostic->source_name == "test.egg");
    return *analyzed.diagnostic;
}

const egg::SemanticInfo& require_success(const Analyzed& analyzed) {
    REQUIRE(analyzed.diagnostic == nullptr);
    REQUIRE(analyzed.info != nullptr);
    return *analyzed.info;
}

} // namespace

TEST_CASE("Семантика: демонстрационный пример этапа", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun next(n: int): int {
    return n + 1;
}

fun main() {
    let x: int = next(41);
    let y: int = x + 1;
    next(y);
}
)egg";

    const auto& info = require_success(analyze_source(source));

    // В примере два вызова next(): next(41) и next(y).
    REQUIRE(info.calls.size() == 2);

    // Сложения, литералы, обращения к переменным и вызовы должны получить типы.
    REQUIRE_FALSE(info.expression_types.empty());

    // Параметр n и локальные x, y должны получить слоты.
    REQUIRE_FALSE(info.local_slots.empty());
}

TEST_CASE("Семантика: next(true) даёт диагностику типа", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun next(n: int): int {
    return n + 1;
}

fun main() {
    next(true);
}
)egg";

    const auto& diagnostic = require_error(
        analyze_source(source),
        egg::SemanticError::InvalidType
    );

    // Аргумент true начинается на строке 6, столбце 10.
    REQUIRE(diagnostic.range.begin.line == 6);
    REQUIRE(diagnostic.range.begin.column == 10);
}

TEST_CASE("Семантика: повторный analyze даёт тот же результат", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun f(x: int): int {
    return x;
}

fun main() {
    let value: int = f(1);
    value;
}
)egg";

    egg::Lexer lexer(source, "test.egg");
    const egg::LexResult lexed = lexer.tokenize();

    REQUIRE_FALSE(lexed.error.has_value());

    egg::Parser parser(lexed.tokens, "test.egg");
    const egg::ParseResult parsed = parser.parse();

    const egg::ast::Program* program = std::get_if<egg::ast::Program>(&parsed);
    REQUIRE(program != nullptr);

    const egg::SemanticResult first = egg::analyze(*program);
    const egg::SemanticResult second = egg::analyze(*program);

    const auto* first_info = std::get_if<egg::SemanticInfo>(&first);
    const auto* second_info = std::get_if<egg::SemanticInfo>(&second);

    REQUIRE(first_info != nullptr);
    REQUIRE(second_info != nullptr);
    REQUIRE(first_info->expression_types.size() == second_info->expression_types.size());
    REQUIRE(first_info->local_slots.size() == second_info->local_slots.size());
    REQUIRE(first_info->calls.size() == second_info->calls.size());
}

TEST_CASE("Семантика: повторное объявление функции запрещено", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun f() {}
fun f() {}

fun main() {}
)egg";

    require_error(
        analyze_source(source),
        egg::SemanticError::DuplicateName
    );
}

TEST_CASE("Семантика: вызов необъявленной функции запрещён", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun main() {
    f();
}
)egg";

    require_error(
        analyze_source(source),
        egg::SemanticError::UnknownName
    );
}

TEST_CASE("Семантика: повторное объявление локальной переменной запрещено", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun main() {
    let x: int = 1;
    let x: bool = true;
}
)egg";

    require_error(
        analyze_source(source),
        egg::SemanticError::DuplicateName
    );
}

TEST_CASE("Семантика: переменная из внутреннего блока не видна снаружи", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun main() {
    if (true) {
        let y: bool = true;
    }

    y;
}
)egg";

    require_error(
        analyze_source(source),
        egg::SemanticError::UnknownName
    );
}

TEST_CASE("Семантика: использование переменной до объявления запрещено", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun main() {
    x;
    let x: int = 1;
}
)egg";

    require_error(
        analyze_source(source),
        egg::SemanticError::UnknownName
    );
}

TEST_CASE("Семантика: вызов с неверным типом аргумента запрещён", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun f(x: int) {}

fun main() {
    f(true);
}
)egg";

    require_error(
        analyze_source(source),
        egg::SemanticError::InvalidType
    );
}

TEST_CASE("Семантика: вызов с лишним аргументом запрещён", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun f(x: int) {}

fun main() {
    f(1, 2);
}
)egg";

    require_error(
        analyze_source(source),
        egg::SemanticError::InvalidCall
    );
}

TEST_CASE("Семантика: вызов без обязательного аргумента запрещён", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun f(x: int) {}

fun main() {
    f();
}
)egg";

    require_error(
        analyze_source(source),
        egg::SemanticError::InvalidCall
    );
}

TEST_CASE("Семантика: присваивание несовместимого типа запрещено", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun main() {
    let x: int = 1;
    x = true;
}
)egg";

    require_error(
        analyze_source(source),
        egg::SemanticError::InvalidType
    );
}

TEST_CASE("Семантика: присваивание литералу запрещено", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun main() {
    1 = 2;
}
)egg";

    require_error(
        analyze_source(source),
        egg::SemanticError::InvalidTarget
    );
}

TEST_CASE("Семантика: break вне цикла запрещён", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun main() {
    break;
}
)egg";

    require_error(
        analyze_source(source),
        egg::SemanticError::InvalidControlFlow
    );
}

TEST_CASE("Семантика: break внутри цикла разрешён", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun main() {
    while (true) {
        break;
    }
}
)egg";

    require_success(analyze_source(source));
}

TEST_CASE("Семантика: недостижимый код после return запрещён", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun f(): int {
    return 1;
    2;
}

fun main() {
    f();
}
)egg";

    require_error(
        analyze_source(source),
        egg::SemanticError::InvalidControlFlow
    );
}

TEST_CASE("Семантика: условие while должно быть bool", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun main() {
    while (1) {}
}
)egg";

    require_error(
        analyze_source(source),
        egg::SemanticError::InvalidType
    );
}

TEST_CASE("Семантика: class не поддерживается", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
class C {}

fun main() {}
)egg";

    require_error(
        analyze_source(source),
        egg::SemanticError::UnsupportedFeature
    );
}

TEST_CASE("Семантика: this не поддерживается", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun main() {
    this;
}
)egg";

    require_error(
        analyze_source(source),
        egg::SemanticError::UnsupportedFeature
    );
}

TEST_CASE("Семантика: char не поддерживается", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun main() {
    let c: char = 'a';
}
)egg";

    require_error(
        analyze_source(source),
        egg::SemanticError::UnsupportedFeature
    );
}

TEST_CASE("Семантика: строковые литералы не поддерживаются", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun main() {
    "text";
}
)egg";

    require_error(
        analyze_source(source),
        egg::SemanticError::UnsupportedFeature
    );
}

TEST_CASE("Семантика: векторы не поддерживаются", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun main() {
    let v: vector<int> = [];
}
)egg";

    require_error(
        analyze_source(source),
        egg::SemanticError::UnsupportedFeature
    );
}

TEST_CASE("Семантика: read_line не поддерживается", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun main() {
    read_line();
}
)egg";

    require_error(
        analyze_source(source),
        egg::SemanticError::UnsupportedFeature
    );
}

TEST_CASE("Семантика: exit не поддерживается", "[semantic][spec][!mayfail]") {
    const std::string source = R"egg(
fun main() {
    exit();
}
)egg";

    require_error(
        analyze_source(source),
        egg::SemanticError::UnsupportedFeature
    );
}