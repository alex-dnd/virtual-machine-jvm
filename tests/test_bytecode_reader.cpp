#include "egg/bytecode.h"

#include <catch2/catch_test_macros.hpp>
#include <initializer_list>

namespace {

using namespace egg::bytecode;

Module source_module(const std::string &source) {
    auto result = compile(source, "reader.egg");
    REQUIRE(std::holds_alternative<Module>(result));
    return std::get<Module>(std::move(result));
}

} // namespace

TEST_CASE("Reader round-trips compound metadata and source positions", "[bytecode][reader]") {
    const auto bytes = serialize(source_module(R"egg(
class Node {
    vector<Node> children;
    int value;
    constructor(int x) { this.value = x; }
    fn get() -> int { return this.value; }
}
fn main() {
    vector<vector<Node>> items = vector<vector<Node>>[vector<Node>[Node(5)]];
    println(items[0][0].get());
}
)egg"));
    const auto decoded = deserialize(bytes);
    REQUIRE(std::holds_alternative<Module>(decoded));
    CHECK(serialize(std::get<Module>(decoded)) == bytes);
}

TEST_CASE("Reader rejects every truncated prefix of a valid file", "[bytecode][reader]") {
    auto bytes = serialize(source_module("fn main() { println(42); }"));
    while (!bytes.empty()) {
        bytes.pop_back();
        CAPTURE(bytes.size());
        REQUIRE(std::holds_alternative<LoadDiagnostic>(deserialize(bytes)));
    }
}

TEST_CASE("Reader permits unknown optional sections and rejects required ones",
          "[bytecode][reader]") {
    auto bytes = serialize(source_module("fn main() {}"));
    bytes[8] = 8;
    bytes.insert(bytes.end(), {0x20, 0, 0, 0x80, 1, 0, 0, 0, 0xFF});
    REQUIRE(std::holds_alternative<Module>(deserialize(bytes)));
    bytes[bytes.size() - 6] = 0;
    CHECK(std::holds_alternative<LoadDiagnostic>(deserialize(bytes)));
}

TEST_CASE("Reader rejects invalid jump targets with a function and instruction index",
          "[bytecode][reader]") {
    auto module = source_module("fn main() { while (false) {} }");
    auto &fn = module.functions.at(module.entry);
    REQUIRE(fn.code.at(1).opcode == Opcode::JumpIfFalse);
    fn.code[1].operand = static_cast<Id>(fn.code.size());
    const auto result = deserialize(serialize(module));
    const auto *error = std::get_if<LoadDiagnostic>(&result);
    REQUIRE(error);
    CHECK(error->byte_offset > 12);
    CHECK(error->function == module.entry);
    CHECK(error->pc == 1);
}

TEST_CASE("Reader checks the metadata of unexecuted classes", "[bytecode][reader]") {
    auto module = source_module("class Node { vector<Node> children; } fn main() {}");
    auto &field = module.classes.front().fields.front();
    REQUIRE(module.types[field.type].kind == TypeKind::Vector);
    field.type = module.types[field.type].reference;
    const auto result = deserialize(serialize(module));
    const auto *error = std::get_if<LoadDiagnostic>(&result);
    REQUIRE(error);
    CHECK(error->message == "Cycle in by-value class fields");
}
