#include "egg/bytecode.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <limits>

namespace {

using namespace egg::bytecode;

Module compile_module(std::string source) {
    auto result = compile(std::move(source), "example.egg");
    if (const auto *error = std::get_if<CompileDiagnostic>(&result))
        FAIL(error->message);
    return std::get<Module>(std::move(result));
}

std::vector<std::uint8_t> reference_image() {
    // Canonical println(42) file from the on-disk format specification.
    constexpr char hex[] = "424F494C010000000700000001000000"
                           "1B00000002000000040000006D61696E"
                           "0B0000006578616D706C652E65676702"
                           "0000000D000000050000000001020304"
                           "03000000030000000400000000000000"
                           "040000000D00000001000000012A0000"
                           "00000000000500000028000000010000"
                           "000000000000FFFFFFFF000000000000"
                           "0000000000000300000001000000001E"
                           "010000001C0600000004000000000000"
                           "00070000005C00000001000000030000"
                           "00010000001400000001000000150000"
                           "00160000000100000017000000010000"
                           "000C000000010000000D000000170000"
                           "00010000001800000001000000190000"
                           "00010000001A00000019000000010000"
                           "001A000000";
    const auto digit = [](char character) {
        return character <= '9' ? character - '0' : character - 'A' + 10;
    };
    std::vector<std::uint8_t> bytes;
    for (std::size_t i = 0; i + 1 < sizeof(hex) - 1; i += 2)
        bytes.push_back(static_cast<std::uint8_t>(digit(hex[i]) * 16 + digit(hex[i + 1])));
    return bytes;
}

} // namespace

TEST_CASE("The compiler emits the documented .boiled example byte for byte", "[bytecode]") {
    CHECK(serialize(compile_module("fn main() { println(42); }")) == reference_image());
}

TEST_CASE("Vector assignment computes the destination before popping its value", "[bytecode]") {
    const auto module = compile_module(R"egg(
fn main() {
    vector<Item> xs = vector<Item>[Item(1), Item(2)];
    xs[0] = xs.pop();
    println(xs[0].get());
    println(Item(7).get());
}
class Item {
    int number;
    constructor(int n) { this.number = n; }
    fn get() -> int { return this.number; }
}
)egg");
    REQUIRE(module.classes.size() == 1);
    const auto &cls = module.classes.front();
    REQUIRE(cls.constructor != none);
    REQUIRE(cls.methods.size() == 1);
    CHECK(module.functions.at(cls.constructor).kind == FunctionKind::Constructor);
    CHECK(module.functions.at(cls.methods.front()).owner == 0);

    const auto &main = module.functions.at(module.entry);
    const auto &code = main.code;
    const auto write = std::find_if(code.begin(), code.end(), [](const Instruction &item) {
        return item.opcode == Opcode::WritePlace;
    });
    REQUIRE(write != code.end());
    REQUIRE(write - code.begin() >= 5);
    CHECK((write - 5)->opcode == Opcode::LocalPlace);
    CHECK((write - 4)->opcode == Opcode::Const);
    CHECK((write - 3)->opcode == Opcode::IndexPlace);
    CHECK((write - 2)->opcode == Opcode::LocalPlace);
    CHECK((write - 1)->opcode == Opcode::Builtin);
    CHECK((write - 1)->operand == static_cast<Id>(Builtin::VectorPop));

    const auto last_method = std::find_if(code.rbegin(), code.rend(), [](const Instruction &item) {
        return item.opcode == Opcode::CallMethod;
    });
    REQUIRE(last_method != code.rend());
    REQUIRE(last_method != code.rbegin());
    CHECK(last_method->operand == cls.methods.front());
    CHECK((last_method - 1)->opcode == Opcode::EndLocal);
    CHECK((last_method - 1)->operand == (last_method + 1)->operand);
}

TEST_CASE("A loop cleans up block slots on break and continue", "[bytecode]") {
    const auto module = compile_module(R"egg(
fn main() {
    while (true) {
        int local;
        if (false) { continue; }
        break;
    }
}
)egg");
    const auto &code = module.functions.at(module.entry).code;
    REQUIRE(code.size() == 11);
    CHECK(code[1].opcode == Opcode::JumpIfFalse);
    CHECK(code[1].operand == 10);
    CHECK(code[6].opcode == Opcode::EndLocal);
    CHECK(code[7].opcode == Opcode::Jump);
    CHECK(code[7].operand == 0);
    CHECK(code[8].opcode == Opcode::EndLocal);
    CHECK(code[9].opcode == Opcode::Jump);
    CHECK(code[9].operand == 10);
    CHECK(code[10].opcode == Opcode::Return);
}

TEST_CASE("Short-circuit branches skip the right operand and preserve int64 minimum",
          "[bytecode]") {
    const auto module = compile_module(R"egg(
fn main() {
    println(false && read_int() == 0);
    println(-9223372036854775808);
}
)egg");
    const auto &code = module.functions.at(module.entry).code;
    REQUIRE(code.size() == 11);
    CHECK(code[1].opcode == Opcode::JumpIfFalse);
    CHECK(code[1].operand == 6);
    CHECK(code[2].opcode == Opcode::Builtin);
    CHECK(code[2].operand == static_cast<Id>(Builtin::ReadInt));
    CHECK(code[5].opcode == Opcode::Jump);
    CHECK(code[5].operand == 7);
    CHECK(code[8].opcode == Opcode::Const);
    CHECK(std::get<std::int64_t>(module.constants.at(code[8].operand)) ==
          std::numeric_limits<std::int64_t>::min());
}

TEST_CASE("Invalid source returns its diagnostic instead of a bytecode module", "[bytecode]") {
    const auto result = compile("fn main() { int n = true; }", "invalid.egg");
    const auto *error = std::get_if<CompileDiagnostic>(&result);
    REQUIRE(error);
    CHECK(error->source_name == "invalid.egg");
    CHECK(error->range.begin.column == 21);
}
