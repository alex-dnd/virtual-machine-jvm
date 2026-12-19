#include "egg/vm.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <sstream>

namespace {

using namespace egg;

bytecode::Module source_module(const std::string &source) {
    auto compiled = bytecode::compile(source, "test.egg");
    REQUIRE(std::holds_alternative<bytecode::Module>(compiled));
    return std::get<bytecode::Module>(std::move(compiled));
}

struct Execution {
    std::string output;
    std::optional<vm::Diagnostic> error;
};

Execution execute(const bytecode::Module &module, const std::string &input = {}) {
    const auto bytes = bytecode::serialize(module);
    const auto decoded = bytecode::deserialize(bytes);
    REQUIRE(std::holds_alternative<bytecode::Module>(decoded));
    std::istringstream commands(input);
    std::ostringstream result;
    auto error = vm::run(std::get<bytecode::Module>(decoded), commands, result);
    return {result.str(), std::move(error)};
}

} // namespace

TEST_CASE("VM reads an int and executes a loop with break and continue", "[vm]") {
    const auto module = source_module(R"egg(fn main() {
    int n = read_int();
    int sum;
    while (n > 0) {
        int current = n;
        n = n - 1;
        if (current == 3) { continue; }
        if (current == 1) { break; }
        sum = sum + current;
    }
    println(sum);
}
)egg");
    const auto run = execute(module, " +5\t\r\n");
    REQUIRE_FALSE(run.error);
    CHECK(run.output == "11\n");
}

TEST_CASE("VM uses independent frames and restores the caller's operand stack", "[vm]") {
    const auto module = source_module(R"egg(fn main() {
    println(1 + factorial(5));
    twice(true, 7);
}
fn factorial(int n) -> int {
    if (n <= 1) { return 1; }
    int saved = n;
    return saved * factorial(n - 1);
}
fn twice(bool yes, int n) {
    if (yes) {
        println(n - 2);
        println(n % 3);
    }
}
)egg");
    const auto run = execute(module);
    REQUIRE_FALSE(run.error);
    CHECK(run.output == "121\n5\n1\n");
}

TEST_CASE("VM short-circuits and reports runtime errors at the source position", "[vm]") {
    const auto module = source_module(R"egg(fn main() {
    println(false && 1 / 0 == 0);
    println(8 / 0);
}
)egg");
    const auto run = execute(module);
    REQUIRE(run.error);
    CHECK(run.output == "false\n");
    CHECK(run.error->kind == vm::ErrorKind::Runtime);
    CHECK(run.error->source_name == "test.egg");
    CHECK(run.error->range.begin.line == 3);
    CHECK(run.error->range.begin.column == 15);
    CHECK(run.error->message == "Division by zero");
}

TEST_CASE("VM checks signed arithmetic before evaluating the operation", "[vm]") {
    for (const std::string expr :
         {"9223372036854775807 + 1", "-9223372036854775808 - 1", "-9223372036854775808 / -1",
          "-9223372036854775808 % -1", "-(-9223372036854775808)", "-9223372036854775808 * -1"}) {
        CAPTURE(expr);
        const auto run = execute(source_module("fn main() { println(" + expr + "); }"));
        REQUIRE(run.error);
        CHECK(run.error->kind == vm::ErrorKind::Runtime);
        CHECK(run.error->message == "Integer overflow");
    }
    const auto run = execute(source_module("fn main() { println(-9223372036854775808 * 1); }"));
    REQUIRE_FALSE(run.error);
    CHECK(run.output == "-9223372036854775808\n");
}

TEST_CASE("VM rejects int inputs outside the documented grammar", "[vm]") {
    const auto module = source_module("fn main() { println(read_int()); }");
    for (const std::string input : {"", "+-1\n", "1 2\n", "9223372036854775808\n", "123\r"}) {
        CAPTURE(input);
        const auto run = execute(module, input);
        REQUIRE(run.error);
        CHECK(run.error->kind == vm::ErrorKind::Runtime);
        CHECK(run.output.empty());
    }
    const auto run = execute(module, "-9223372036854775808");
    REQUIRE_FALSE(run.error);
    CHECK(run.output == "-9223372036854775808\n");
}

TEST_CASE("Operand stack and slot checks are performed on the executed path", "[vm]") {
    auto module = source_module("fn main() { if (read_int() > 0) { println(1); } }");
    auto &instructions = module.functions.at(module.entry).code;
    const auto instruction =
        std::find_if(instructions.begin(), instructions.end(), [](const auto &op) {
            return op.opcode == bytecode::Opcode::Builtin &&
                   op.operand == static_cast<bytecode::Id>(bytecode::Builtin::Println);
        });
    REQUIRE(instruction != instructions.end());
    instruction->opcode = bytecode::Opcode::IAdd;
    const auto skipped = execute(module, "0");
    CHECK_FALSE(skipped.error);
    const auto executed = execute(module, "1");
    REQUIRE(executed.error);
    CHECK(executed.error->kind == vm::ErrorKind::InvalidBytecode);
    CHECK(executed.error->message == "Operand stack underflow");
}

TEST_CASE("VM checks local lifetime, call type and returned value type", "[vm]") {
    SECTION("Reading a declared slot before initialization") {
        auto module = source_module("fn main() { int n = 1; }");
        auto &code = module.functions.at(module.entry).code;
        code.front().opcode = bytecode::Opcode::LoadLocal;
        code.front().operand = 0;
        const auto run = execute(module);
        REQUIRE(run.error);
        CHECK(run.error->message == "Local slot is not live");
    }
    SECTION("Wrong argument type") {
        auto module = source_module("fn main() { f(5); } fn f(int x) {}");
        module.constants[0] = false;
        const auto run = execute(module);
        REQUIRE(run.error);
        CHECK(run.error->message == "Call argument type does not match the parameter type");
    }
    SECTION("Wrong return type") {
        auto module = source_module("fn main() { println(f()); } fn f() -> int { return 5; }");
        module.constants[0] = true;
        const auto run = execute(module);
        REQUIRE(run.error);
        CHECK(run.error->function == "f");
        CHECK(run.error->message == "Returned value does not match the function type");
    }
}

TEST_CASE("EXIT_TEXT keeps the decoded bytes and stops execution", "[vm]") {
    const auto run = execute(source_module("fn main() { exit(\"a\\0b\"); println(9); }"));
    REQUIRE(run.error);
    CHECK(run.error->kind == vm::ErrorKind::Exit);
    CHECK(run.error->message == std::string("a\0b", 3));
    CHECK(run.output.empty());
}

// ---------------------------------------------------------------- 7.4: места хранения в слотах
// Индексные сценарии (V7-18…V7-22) лежат в test_vm_vectors.cpp и оживут после векторов 7.3.

namespace {

std::vector<bytecode::Opcode> opcodes(const bytecode::Function &function) {
    std::vector<bytecode::Opcode> result;
    for (const auto &instruction : function.code)
        result.push_back(instruction.opcode);
    return result;
}

} // namespace

TEST_CASE("Assignment writes a local slot through LOCAL_PLACE and WRITE_PLACE", "[vm][places]") {
    const auto module = source_module("fn main() { int x = 1; x = x + 4; println(x); }");
    const auto code = opcodes(module.functions.at(module.entry));
    REQUIRE(std::find(code.begin(), code.end(), bytecode::Opcode::LocalPlace) != code.end());
    REQUIRE(std::find(code.begin(), code.end(), bytecode::Opcode::WritePlace) != code.end());
    const auto run = execute(module);
    REQUIRE_FALSE(run.error);
    CHECK(run.output == "5\n");
}

TEST_CASE("Place checks reject invalid bytecode on the executed path", "[vm][places]") {
    auto module = source_module("fn main() { int x = 1; x = 5; println(x); }");
    auto &code = module.functions.at(module.entry).code;
    const auto write = std::find_if(code.begin(), code.end(), [](const auto &op) {
        return op.opcode == bytecode::Opcode::WritePlace;
    });
    REQUIRE(write != code.end());

    SECTION("INDEX_PLACE on a place that is not a vector") {
        auto index = *write;
        index.opcode = bytecode::Opcode::IndexPlace;
        code.insert(write, index);
        const auto run = execute(module);
        REQUIRE(run.error);
        CHECK(run.error->kind == vm::ErrorKind::InvalidBytecode);
        CHECK(run.error->message == "Index step requires a vector");
        CHECK(run.output.empty());
    }
    SECTION("WRITE_PLACE with a value of another type") {
        const auto constant = std::prev(write);
        REQUIRE(constant->opcode == bytecode::Opcode::Const);
        module.constants[constant->operand] = true;
        const auto run = execute(module);
        REQUIRE(run.error);
        CHECK(run.error->kind == vm::ErrorKind::InvalidBytecode);
        CHECK(run.error->message == "Value type does not match the place type");
    }
    SECTION("READ_PLACE needs a place, not a value") {
        write->opcode = bytecode::Opcode::ReadPlace;
        const auto run = execute(module);
        REQUIRE(run.error);
        CHECK(run.error->kind == vm::ErrorKind::InvalidBytecode);
        CHECK(run.error->message == "Expected a place on the operand stack");
    }
}
