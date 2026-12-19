// Инструменты итерации 8: дизассемблер, ассемблер и трассировка (задачи 8.5–8.7).
// Сценарии — docs/vm-test-plan.md, раздел «Итерация 8».

#include "vm_helpers.h"

#include "egg/asm.h"
#include "egg/disasm.h"

#include <sstream>
#include <string>
#include <variant>

using namespace egg;
using namespace egg::vm_test;

namespace {

const char *inc_source = R"egg(fn inc(int x) -> int { return x + 1; }
fn main() { println(inc(2)); }
)egg";

bytecode::Module assemble_text(const std::string &text, const std::string &name = "test.asm") {
    auto result = bytecode::assemble(text, name);
    if (const auto *error = std::get_if<bytecode::AsmDiagnostic>(&result))
        FAIL("asm error " << error->range.begin.line << ':' << error->range.begin.column << ": "
                          << error->message);
    return std::get<bytecode::Module>(std::move(result));
}

std::string last_line(const std::string &text) {
    const auto end = text.find_last_not_of('\n');
    if (end == std::string::npos)
        return {};
    auto begin = text.rfind('\n', end);
    begin = begin == std::string::npos ? 0 : begin + 1;
    return text.substr(begin, end - begin + 1);
}

} // namespace

TEST_CASE("T8-01 disassembler prints mnemonics and decoded operands", "[vm][tools][iter8]") {
    const auto text = bytecode::disassemble(source_module(inc_source));
    CHECK(text.find("0 LOAD_LOCAL 0 ; int") != std::string::npos);
    CHECK(text.find("1 CONST 0 ; 1") != std::string::npos);
    CHECK(text.find("2 IADD") != std::string::npos);
    CHECK(text.find("3 RETURN_VALUE") != std::string::npos);
    CHECK(text.find("1 CALL 0 ; inc") != std::string::npos);
    CHECK(text.find("2 BUILTIN PRINTLN") != std::string::npos);
    CHECK(text.find("3 RETURN") != std::string::npos);
    CHECK(text.find("entry 1 ; main") != std::string::npos);
}

TEST_CASE("T8-02 disasm, asm and run keep the program", "[vm][tools][iter8]") {
    const auto module = source_module(R"egg(class Box {
    int value;
    fn bump() {
        this.value = this.value + 2;
    }
}
fn main() {
    Box box = Box();
    box.bump();
    vector<int> items = vector<int>[1, 2, 3];
    items.push(4);
    println(box.value + items.size);
}
)egg");
    const auto first = bytecode::disassemble(module);
    const auto rebuilt = assemble_text(first);
    CHECK(bytecode::disassemble(rebuilt) == first);

    const auto original = execute(module);
    REQUIRE_FALSE(original.error);
    const auto roundtrip = execute(rebuilt);
    REQUIRE_FALSE(roundtrip.error);
    CHECK(original.output == "6\n");
    CHECK(roundtrip.output == original.output);
}

TEST_CASE("T8-03 assembler reports an unknown mnemonic with a position", "[vm][tools][iter8]") {
    const auto result = bytecode::assemble(
        "function 0 \"main\" global none 0 0\n"
        "0 NOPE\n",
        "bad.asm");
    const auto *error = std::get_if<bytecode::AsmDiagnostic>(&result);
    REQUIRE(error != nullptr);
    CHECK(error->source_name == "bad.asm");
    CHECK(error->range.begin.line == 2);
    CHECK(error->range.begin.column == 3);
    CHECK(error->message.find("Unknown mnemonic") != std::string::npos);
}

TEST_CASE("Char conversions survive disassembly and assembly", "[vm][tools]") {
    const auto module = source_module("fn main() { char c = 'A' + 129; println(c); }");
    const auto text = bytecode::disassemble(module);
    CHECK(text.find("CHAR_TO_INT") != std::string::npos);
    CHECK(text.find("INT_TO_CHAR") != std::string::npos);

    const auto rebuilt = assemble_text(text);
    CHECK(bytecode::disassemble(rebuilt) == text);
    const auto run = execute(rebuilt);
    REQUIRE_FALSE(run.error);
    CHECK(run.output == "B\n");
}

TEST_CASE("T8-04 assembler reports an unknown label with a position", "[vm][tools][iter8]") {
    const auto result = bytecode::assemble(
        "function 0 \"main\" global none 0 0\n"
        "0 JUMP nowhere\n",
        "bad.asm");
    const auto *error = std::get_if<bytecode::AsmDiagnostic>(&result);
    REQUIRE(error != nullptr);
    CHECK(error->range.begin.line == 2);
    CHECK(error->range.begin.column == 8);
    CHECK(error->message.find("Unknown label") != std::string::npos);
}

TEST_CASE("T8-05 assembler builds the inc and main example", "[vm][tools][iter8]") {
    const auto module = assemble_text(R"asm(; egg asm v1

type 0 void
type 1 int
type 2 bool
type 3 char
type 4 vector 3

constant 0 int 1
constant 1 int 2

function 0 "inc" global none 1 1
slot 1
0 LOAD_LOCAL 0
1 CONST 0
2 IADD
3 RETURN_VALUE

function 1 "main" global none 0 0
0 CONST 1
1 CALL 0
2 BUILTIN PRINTLN
3 RETURN

entry 1
)asm");
    const auto run = execute(module);
    REQUIRE_FALSE(run.error);
    CHECK(run.output == "3\n");
}

TEST_CASE("T8-06 trace journal shows call depth and operand stacks", "[vm][tools][iter8]") {
    const auto module = source_module(inc_source);
    std::istringstream input;
    std::ostringstream output;
    std::ostringstream journal;
    const auto error = vm::run(module, input, output, &journal);
    REQUIRE_FALSE(error);
    CHECK(output.str() == "3\n");

    const auto text = journal.str();
    CHECK(text.find("inc 2: IADD | stack: [2, 1]") != std::string::npos);
    CHECK(text.find("inc 3: RETURN_VALUE | stack: [3]") != std::string::npos);
    CHECK(text.find(">> enter inc") != std::string::npos);
    CHECK(text.find("<< leave inc") != std::string::npos);
}

TEST_CASE("T8-07 trace does not change output and ends at the failing instruction",
          "[vm][tools][iter8]") {
    const auto program = R"egg(fn main() {
    println(7);
}
)egg";
    const auto module = source_module(program);
    const auto plain = execute(module);

    std::istringstream input;
    std::ostringstream output;
    std::ostringstream journal;
    const auto error = vm::run(module, input, output, &journal);
    REQUIRE_FALSE(error);
    CHECK(output.str() == plain.output);
    CHECK(journal.str().find("main 1: BUILTIN PRINTLN") != std::string::npos);

    const auto failing = source_module(R"egg(fn main() {
    vector<int> items = vector<int>[];
    items.pop();
}
)egg");
    std::istringstream failing_input;
    std::ostringstream failing_output;
    std::ostringstream failing_journal;
    const auto failure = vm::run(failing, failing_input, failing_output, &failing_journal);
    REQUIRE(failure.has_value());
    CHECK(failure->kind == vm::ErrorKind::Runtime);
    CHECK(last_line(failing_journal.str()).find("BUILTIN VEC_POP") != std::string::npos);
}

TEST_CASE("T8-08 assembler rejects a second entry directive", "[vm][tools][iter8]") {
    const std::string program = R"asm(type 0 void
type 1 int
type 2 bool
type 3 char
type 4 vector 3
function 0 "main" global none 0 0
0 RETURN
)asm";
    for (const auto *entry : {"0", "4294967295"}) {
        CAPTURE(entry);
        const auto result =
            bytecode::assemble(program + "entry " + entry + "\n  entry 0\n", "duplicate.asm");
        const auto *error = std::get_if<bytecode::AsmDiagnostic>(&result);
        REQUIRE(error);
        CHECK(error->source_name == "duplicate.asm");
        CHECK(error->range.begin.line == 9);
        CHECK(error->range.begin.column == 3);
        CHECK(error->message == "Duplicate entry directive");
    }
}

TEST_CASE("T8-09 assembler locates an invalid jump target in the source", "[vm][tools][iter8]") {
    const auto result = bytecode::assemble(R"asm(type 0 void
type 1 int
type 2 bool
type 3 char
type 4 vector 3
function 0 "main" global none 0 0
0 JUMP 10
1 RETURN
entry 0
)asm",
                                           "bad_jump.asm");
    const auto *error = std::get_if<bytecode::AsmDiagnostic>(&result);
    REQUIRE(error);
    CHECK(error->source_name == "bad_jump.asm");
    CHECK(error->range.begin.line == 7);
    CHECK(error->range.begin.column == 1);
    CHECK(error->message.find("Jump target is outside its function") != std::string::npos);
}

TEST_CASE("T8-10 escaped names survive disassembly and stay on one trace line",
          "[vm][tools][iter8]") {
    const auto original = assemble_text(R"asm(type 0 void
type 1 int
type 2 bool
type 3 char
type 4 vector 3
type 5 class 0
class 0 "Box\nname" ctor none
field 0 "field\tname" 1
method 0
constant 0 int 42
function 0 "read\r\nvalue" method 0 1 0
0 CONST 0
1 RETURN_VALUE
function 1 "main" global none 0 0
slot 5
0 CONSTRUCT 0
1 STORE_LOCAL 0
2 LOCAL_PLACE 0
3 CALL_METHOD 0
4 BUILTIN PRINTLN
5 RETURN
entry 1
)asm");
    const auto listing = bytecode::disassemble(original);
    const auto rebuilt = assemble_text(listing);
    CHECK(bytecode::disassemble(rebuilt) == listing);
    CHECK(rebuilt.strings[rebuilt.classes[0].name] == "Box\nname");
    CHECK(rebuilt.strings[rebuilt.classes[0].fields[0].name] == "field\tname");
    CHECK(rebuilt.strings[rebuilt.functions[0].name] == "read\r\nvalue");

    std::istringstream input;
    std::ostringstream output;
    std::ostringstream journal;
    const auto error = vm::run(rebuilt, input, output, &journal);
    REQUIRE_FALSE(error);
    CHECK(output.str() == "42\n");
    CHECK(journal.str().find(R"(Box\x0Aname.read\x0D\x0Avalue 0: CONST)") != std::string::npos);
}
