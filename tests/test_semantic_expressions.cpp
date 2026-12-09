#if __has_include(<catch2/catch_test_macros.hpp>)
#include <catch2/catch_test_macros.hpp>
#else
#include <catch2/catch.hpp>
#endif

#include "egg/lexer.h"
#include "egg/parser.h"
#include "egg/semantic.h"

#include <cstddef>
#include <string>
#include <utility>
#include <variant>

namespace {

namespace ast = egg::ast;

ast::Program parse_program(const std::string &source,
                           const std::string &source_name = "expressions.egg") {
    auto lexed = egg::Lexer(source, source_name).tokenize();
    REQUIRE_FALSE(lexed.error.has_value());

    auto parsed = egg::Parser(std::move(lexed.tokens), source_name).parse();
    REQUIRE(std::holds_alternative<ast::Program>(parsed));
    return std::get<ast::Program>(std::move(parsed));
}

const ast::FunctionDecl &function(const ast::Program &program,
                                  std::size_t declaration_index) {
    REQUIRE(declaration_index < program.declarations.size());
    const auto *result = std::get_if<ast::FunctionDecl>(
        &program.declarations[declaration_index]);
    REQUIRE(result);
    return *result;
}

const egg::SemanticDiagnostic &diagnostic(const egg::SemanticResult &result) {
    REQUIRE(std::holds_alternative<egg::SemanticDiagnostic>(result));
    return std::get<egg::SemanticDiagnostic>(result);
}

const egg::SemanticInfo &semantic_info(const egg::SemanticResult &result) {
    REQUIRE(std::holds_alternative<egg::SemanticInfo>(result));
    return std::get<egg::SemanticInfo>(result);
}

void check_single_line_range(egg::SourceRange range, const std::string &source,
                             const std::string &fragment) {
    const auto begin = source.find(fragment);
    REQUIRE(begin != std::string::npos);
    CHECK(range.begin.byte_offset == begin);
    CHECK(range.end.byte_offset == begin + fragment.size());
    CHECK(range.begin.line == 1);
    CHECK(range.end.line == 1);
    CHECK(range.begin.column == begin + 1);
    CHECK(range.end.column == begin + fragment.size() + 1);
}

} // namespace

TEST_CASE("Comparison expressions receive bool annotations",
          "[semantic][expressions]") {
    const std::string source = "fn main() { bool result = 1 < 2; }";
    auto program = parse_program(source);
    const auto &main = function(program, 0);
    const auto &declaration = std::get<ast::VariableDecl>(main.body.statements[0]->value);
    const auto &comparison = *declaration.initializer;
    const auto &binary = std::get<ast::BinaryExpr>(comparison.value);

    const auto result = egg::analyze(program);
    const auto &info = semantic_info(result);

    CHECK(info.expression_types.at(&comparison) == egg::SemanticType::Bool);
    CHECK(info.expression_types.at(binary.left.get()) == egg::SemanticType::Int);
    CHECK(info.expression_types.at(binary.right.get()) == egg::SemanticType::Int);
}

TEST_CASE("Invalid binary operand types are rejected",
          "[semantic][expressions]") {
    const std::string source = "fn main() { int result = true + 1; }";
    auto program = parse_program(source, "invalid-types.egg");

    const auto result = egg::analyze(program);
    const auto &error = diagnostic(result);

    CHECK(error.code == egg::SemanticError::InvalidType);
    CHECK(error.source_name == "invalid-types.egg");
    check_single_line_range(error.range, source, "+");
}

TEST_CASE("read_int rejects arguments",
          "[semantic][expressions]") {
    const std::string source = "fn main() { read_int(1); }";
    auto program = parse_program(source, "invalid-call.egg");

    const auto result = egg::analyze(program);
    const auto &error = diagnostic(result);

    CHECK(error.code == egg::SemanticError::InvalidCall);
    CHECK(error.source_name == "invalid-call.egg");
    check_single_line_range(error.range, source, "read_int");
}

TEST_CASE("The minimum int64 value is accepted only under unary minus",
          "[semantic][expressions]") {
    const std::string source =
        "fn main() { int value = -9223372036854775808; }";
    auto program = parse_program(source);
    const auto &main = function(program, 0);
    const auto &declaration = std::get<ast::VariableDecl>(main.body.statements[0]->value);
    const auto &unary_expression = *declaration.initializer;
    const auto &unary = std::get<ast::UnaryExpr>(unary_expression.value);

    const auto result = egg::analyze(program);
    const auto &info = semantic_info(result);

    CHECK(info.expression_types.at(&unary_expression) == egg::SemanticType::Int);
    CHECK(info.expression_types.at(unary.operand.get()) == egg::SemanticType::Int);
}

TEST_CASE("A positive integer magnitude outside int64 is rejected",
          "[semantic][expressions]") {
    const std::string source =
        "fn main() { int value = 9223372036854775808; }";
    auto program = parse_program(source, "integer-range.egg");

    const auto result = egg::analyze(program);
    const auto &error = diagnostic(result);

    CHECK(error.code == egg::SemanticError::IntegerOutOfRange);
    CHECK(error.source_name == "integer-range.egg");
    check_single_line_range(error.range, source, "9223372036854775808");
}

TEST_CASE("Nested calls record both targets and annotate the inner result",
          "[semantic][expressions]") {
    const std::string source =
        "fn main() { println(next(1)); } "
        "fn next(int value) -> int { return value; }";
    auto program = parse_program(source);
    const auto &main = function(program, 0);
    const auto &statement = std::get<ast::ExpressionStmt>(main.body.statements[0]->value);
    const auto &outer_expression = *statement.expression;
    const auto &outer = std::get<ast::CallExpr>(outer_expression.value);
    const auto &inner_expression = *outer.arguments[0];
    const auto &inner = std::get<ast::CallExpr>(inner_expression.value);
    const auto &next = function(program, 1);

    const auto result = egg::analyze(program);
    const auto &info = semantic_info(result);

    REQUIRE(info.calls.count(&outer) == 1);
    REQUIRE(info.calls.count(&inner) == 1);
    CHECK(std::get<egg::BuiltinFunction>(info.calls.at(&outer)) ==
          egg::BuiltinFunction::Println);
    CHECK(std::get<const ast::FunctionDecl *>(info.calls.at(&inner)) == &next);
    CHECK(info.expression_types.at(&outer_expression) == egg::SemanticType::Void);
    CHECK(info.expression_types.at(&inner_expression) == egg::SemanticType::Int);

    // A bare function designator in callee position is not a value expression.
    CHECK(info.expression_types.count(outer.callee.get()) == 0);
    CHECK(info.expression_types.count(inner.callee.get()) == 0);
}

TEST_CASE("Void-returning calls still receive expression annotations",
          "[semantic][expressions]") {
    const std::string source = "fn main() { helper(); } fn helper() {}";
    auto program = parse_program(source);
    const auto &main = function(program, 0);
    const auto &statement = std::get<ast::ExpressionStmt>(main.body.statements[0]->value);
    const auto &call_expression = *statement.expression;
    const auto &call = std::get<ast::CallExpr>(call_expression.value);

    const auto result = egg::analyze(program);
    const auto &info = semantic_info(result);

    CHECK(info.expression_types.at(&call_expression) == egg::SemanticType::Void);
    CHECK(info.calls.count(&call) == 1);
    CHECK(info.expression_types.count(call.callee.get()) == 0);
}

TEST_CASE("Both operands of logical operators are checked",
          "[semantic][expressions]") {
    const std::string source = "fn main() { bool value = false && missing; }";
    auto program = parse_program(source, "logical-right-side.egg");

    const auto result = egg::analyze(program);
    const auto &error = diagnostic(result);

    CHECK(error.code == egg::SemanticError::UnknownName);
    CHECK(error.source_name == "logical-right-side.egg");
    check_single_line_range(error.range, source, "missing");
}

TEST_CASE("Char and text expressions receive their language types",
          "[semantic][expressions]") {
    const std::string source =
        "fn main() { char letter = 'x'; vector<char> text = \"hi\"; }";
    auto program = parse_program(source);
    const auto &main = function(program, 0);
    const auto &letter = std::get<ast::VariableDecl>(main.body.statements[0]->value);
    const auto &text = std::get<ast::VariableDecl>(main.body.statements[1]->value);

    const auto result = egg::analyze(program);
    const auto &info = semantic_info(result);
    CHECK(info.expression_types.at(letter.initializer.get()) == egg::SemanticType::Char);
    CHECK(info.expression_types.at(text.initializer.get()) == egg::SemanticType::vector_of(
        egg::SemanticType::Char));
}

TEST_CASE("Builtins resolve to their targets and return the specified types",
          "[semantic][expressions]") {
    const std::string source =
        "fn main() { print(true); int value = read_int(); }";
    auto program = parse_program(source);
    const auto &main = function(program, 0);
    const auto &print_statement =
        std::get<ast::ExpressionStmt>(main.body.statements[0]->value);
    const auto &print_expression = *print_statement.expression;
    const auto &print_call = std::get<ast::CallExpr>(print_expression.value);
    const auto &read_declaration =
        std::get<ast::VariableDecl>(main.body.statements[1]->value);
    const auto &read_expression = *read_declaration.initializer;
    const auto &read_call = std::get<ast::CallExpr>(read_expression.value);

    const auto result = egg::analyze(program);
    const auto &info = semantic_info(result);

    CHECK(std::get<egg::BuiltinFunction>(info.calls.at(&print_call)) ==
          egg::BuiltinFunction::Print);
    CHECK(std::get<egg::BuiltinFunction>(info.calls.at(&read_call)) ==
          egg::BuiltinFunction::ReadInt);
    CHECK(info.expression_types.at(&print_expression) == egg::SemanticType::Void);
    CHECK(info.expression_types.at(&read_expression) == egg::SemanticType::Int);
}

TEST_CASE("User function arguments must match the declared signature",
          "[semantic][expressions]") {
    const std::string source =
        "fn main() { consume(true); } fn consume(int value) {}";
    auto program = parse_program(source, "bad-argument.egg");

    const auto result = egg::analyze(program);
    const auto &error = diagnostic(result);

    CHECK(error.code == egg::SemanticError::InvalidCall);
    CHECK(error.source_name == "bad-argument.egg");
    check_single_line_range(error.range, source, "true");
}

TEST_CASE("The entry point cannot be called explicitly",
          "[semantic][expressions]") {
    const std::string source = "fn main() { main(); }";
    auto program = parse_program(source, "main-call.egg");

    const auto result = egg::analyze(program);
    const auto &error = diagnostic(result);

    CHECK(error.code == egg::SemanticError::InvalidCall);
    CHECK(error.source_name == "main-call.egg");
    const auto call_position = source.rfind("main");
    REQUIRE(call_position != std::string::npos);
    CHECK(error.range.begin.byte_offset == call_position);
    CHECK(error.range.end.byte_offset == call_position + 4);
}

TEST_CASE("The right side of logical OR is checked statically",
          "[semantic][expressions]") {
    const std::string source = "fn main() { bool value = true || missing; }";
    auto program = parse_program(source, "logical-or-right-side.egg");

    const auto result = egg::analyze(program);
    const auto &error = diagnostic(result);

    CHECK(error.code == egg::SemanticError::UnknownName);
    CHECK(error.source_name == "logical-or-right-side.egg");
    check_single_line_range(error.range, source, "missing");
}

TEST_CASE("A local variable is not a callable function",
          "[semantic][expressions]") {
    const std::string source = "fn main() { int value = 1; value(); }";
    auto program = parse_program(source, "local-call.egg");

    const auto result = egg::analyze(program);
    const auto &error = diagnostic(result);

    CHECK(error.code == egg::SemanticError::InvalidCall);
    CHECK(error.source_name == "local-call.egg");
    const auto call_position = source.rfind("value");
    REQUIRE(call_position != std::string::npos);
    CHECK(error.range.begin.byte_offset == call_position);
    CHECK(error.range.end.byte_offset == call_position + 5);
}

TEST_CASE("Parenthesized expressions preserve their inner type",
          "[semantic][expressions]") {
    const std::string source = "fn main() { bool value = (true); }";
    auto program = parse_program(source);
    const auto &main = function(program, 0);
    const auto &declaration = std::get<ast::VariableDecl>(main.body.statements[0]->value);
    const auto &parenthesized_expression = *declaration.initializer;
    const auto &parenthesized =
        std::get<ast::ParenthesizedExpr>(parenthesized_expression.value);

    const auto result = egg::analyze(program);
    const auto &info = semantic_info(result);

    CHECK(info.expression_types.at(&parenthesized_expression) == egg::SemanticType::Bool);
    CHECK(info.expression_types.at(parenthesized.expression.get()) == egg::SemanticType::Bool);
}
