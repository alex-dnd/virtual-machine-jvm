// Сквозные тесты итерации 7: char, текст, векторы, места хранения и динамическая память.
// Сценарии — docs/vm-test-plan.md, раздел «Итерация 7».

#include "vm_helpers.h"

using namespace egg;
using namespace egg::vm_test;

// ---------------------------------------------------------------- 7.1: char, текст, равенство

TEST_CASE("V7-01 char is ordered by ASCII code", "[vm][iter7]") {
    expect_output(R"egg(fn main() {
    println('a' < 'b');
    println('b' <= 'a');
    println('A' < 'a');
    println('\0' < '\x7F');
    println('z' == 'z');
    println('z' != 'y');
}
)egg",
                  "true\nfalse\ntrue\ntrue\ntrue\ntrue\n");
}

TEST_CASE("Char converts to int in arithmetic and narrows on storage", "[vm]") {
    expect_output(R"egg(class Box {
    char letter;
}

fn identity(int value) -> int { return value; }
fn ascii_a() -> int { return 'a'; }

fn main() {
    char letter = 'z';
    int base = read_int();
    letter = (letter + base - 'a') % 26 + 'a';
    println(letter);

    Box box = Box();
    box.letter = 193;
    vector<char> text = vector<char>[194];
    text.push(195);
    text['\0'] = box.letter + 1;
    println(text);

    char low = -1;
    char zero = 128;
    char min = -9223372036854775808;
    char max = 9223372036854775807;
    println(low == 127 && 0 == zero && min == zero && max == low);
    println(-'A' < -64 && 64 < box.letter);
    int code = (letter);
    println(code == ascii_a() && identity('a') == code);
}
)egg",
                  "a\nBC\ntrue\ntrue\ntrue\n", "1\n");
}

TEST_CASE("V7-02 char and text are printed as raw ASCII bytes", "[vm][iter7]") {
    expect_output(R"egg(fn main() {
    char c = 'x';
    print(c);
    println('!');
    vector<char> text = "hello, egg";
    println(text);
    print("a\0b");
    println("\t|");
    char empty;
    println(empty == '\0');
}
)egg",
                  [] {
                      const char expected[] = "x!\nhello, egg\na\0b\t|\ntrue\n";
                      return std::string(expected, sizeof expected - 1);
                  }());
}

TEST_CASE("V7-03 text literal is an ordinary mutable vector<char>", "[vm][iter7]") {
    expect_output(R"egg(fn main() {
    vector<char> s = "ab";
    s.push('c');
    s[0] = 'A';
    println(s);
    println(s.size);
    println(s == vector<char>['A', 'b', 'c']);
    println("" == vector<char>[]);
}
)egg",
                  "Abc\n3\ntrue\ntrue\n");
}

TEST_CASE("V7-04 vector equality compares length and elements", "[vm][iter7]") {
    expect_output(R"egg(fn main() {
    println(vector<int>[1] == vector<int>[1]);
    println(vector<int>[1, 2] == vector<int>[1]);
    println(vector<int>[1, 2] != vector<int>[2, 1]);
    println(vector<int>[] == vector<int>[]);
    println(vector<vector<int>>[vector<int>[1], vector<int>[]] ==
            vector<vector<int>>[vector<int>[1], vector<int>[]]);
    println(vector<bool>[true] == vector<bool>[false]);
}
)egg",
                  "true\nfalse\ntrue\ntrue\ntrue\nfalse\n");
}

TEST_CASE("V7-05 copied nested vector is equal before change and differs after",
          "[vm][iter7]") {
    expect_output(R"egg(fn main() {
    vector<vector<int>> a = vector<vector<int>>[vector<int>[1, 2], vector<int>[3]];
    vector<vector<int>> b = a;
    println(a == b);
    b[0][1] = 9;
    println(a == b);
    println(a[0][1]);
    println(b[0][1]);
    b[1].push(4);
    println(a[1].size);
    println(b[1].size);
}
)egg",
                  "true\nfalse\n2\n9\n1\n2\n");
}

TEST_CASE("V7-06 equality of values that share nested blocks", "[vm][iter7]") {
    // Один и тот же вложенный вектор многократно разделяется до записи; результат сравнения
    // должен совпадать с независимо построенным значением.
    expect_output(R"egg(fn main() {
    vector<int> base = vector<int>[1, 2, 3];
    vector<vector<int>> shared = vector<vector<int>>[base, base, base];
    vector<vector<vector<int>>> deep = vector<vector<vector<int>>>[shared, shared];
    vector<vector<vector<int>>> built = vector<vector<vector<int>>>[
        vector<vector<int>>[vector<int>[1, 2, 3], vector<int>[1, 2, 3], vector<int>[1, 2, 3]],
        vector<vector<int>>[vector<int>[1, 2, 3], vector<int>[1, 2, 3], vector<int>[1, 2, 3]]];
    println(deep == built);
    deep[1][2][0] = 7;
    println(deep == built);
    println(shared[2][0]);
    println(base[0]);
}
)egg",
                  "true\nfalse\n1\n1\n");
}

TEST_CASE("V7-07 read_line strips only the line ending and keeps NUL", "[vm][iter7]") {
    const auto module = source_module(R"egg(fn main() {
    vector<char> a = read_line();
    vector<char> b = read_line();
    vector<char> c = read_line();
    vector<char> d = read_line();
    println(a.size);
    println(b.size);
    println(c.size);
    println(d.size);
    println(a == "x\0y");
    println(b == "crlf");
    println(c == "a\rb");
    println(d);
}
)egg");
    const char input[] = "x\0y\ncrlf\r\na\rb\nlast";
    const auto run = execute(module, std::string(input, sizeof input - 1));
    REQUIRE_FALSE(run.error);
    CHECK(run.output == "3\n4\n3\n4\ntrue\ntrue\ntrue\nlast\n");
}

TEST_CASE("V7-08 read_line accepts an empty line", "[vm][iter7]") {
    const auto run = run_source(R"egg(fn main() {
    vector<char> line = read_line();
    println(line.empty());
}
)egg",
                                "\n");
    REQUIRE_FALSE(run.error);
    CHECK(run.output == "true\n");
}

TEST_CASE("V7-09 read_line rejects a byte outside ASCII", "[vm][iter7]") {
    const auto module = source_module(R"egg(fn main() {
    println(1);
    vector<char> line = read_line();
    println(2);
}
)egg");
    const auto run = execute(module, "caf\xC3\xA9\n");
    expect_runtime_error_at(run, builtin_range(module, "main", bytecode::Builtin::ReadLine));
    CHECK(run.output == "1\n");
}

TEST_CASE("V7-10 read_line after the end of input is an error", "[vm][iter7]") {
    const auto module = source_module(R"egg(fn main() {
    println(read_line());
    println(read_line());
}
)egg");
    SECTION("Last line without LF is returned, the next read fails") {
        const auto run = execute(module, "only");
        expect_runtime_error_at(run,
                                builtin_range(module, "main", bytecode::Builtin::ReadLine, 1));
        CHECK(run.output == "only\n");
    }
    SECTION("Empty input fails on the first read") {
        const auto run = execute(module, "");
        expect_runtime_error_at(run, builtin_range(module, "main", bytecode::Builtin::ReadLine));
        CHECK(run.output.empty());
    }
}

// ---------------------------------------------------------------- 7.3: инструкции векторов

TEST_CASE("V7-11 push and remove return independent values", "[vm][iter7]") {
    expect_output(R"egg(fn main() {
    vector<int> xs = vector<int>[1, 2];
    xs.push(3);
    int removed = xs.remove(1);
    println(removed);
    println(xs.size);
    println(xs[0]);
    println(xs[1]);
    println(xs == vector<int>[1, 3]);
}
)egg",
                  "2\n2\n1\n3\ntrue\n");
}

TEST_CASE("V7-12 size, empty, pop and clear", "[vm][iter7]") {
    expect_output(R"egg(fn main() {
    vector<int> xs;
    println(xs.empty());
    println(xs.size);
    xs.push(5);
    xs.push(6);
    println(xs.empty());
    println(xs.pop());
    println(xs.size);
    xs.clear();
    println(xs.empty());
    vector<int> literal = vector<int>[];
    println(literal == xs);
}
)egg",
                  "true\n0\nfalse\n6\n1\ntrue\ntrue\n");
}

TEST_CASE("V7-13 vector literal evaluates elements left to right", "[vm][iter7]") {
    expect_output(R"egg(fn say(int x) -> int {
    println(x);
    return x * 10;
}
fn main() {
    vector<int> xs = vector<int>[say(1), say(2), say(3)];
    println(xs[0] + xs[1] + xs[2]);
}
)egg",
                  "1\n2\n3\n60\n");
}

TEST_CASE("V7-14 default values of vector elements and nested vectors",
          "[vm][iter7]") {
    expect_output(R"egg(fn main() {
    vector<vector<char>> rows;
    rows.push("ab");
    rows.push(vector<char>[]);
    rows[1].push('z');
    println(rows.size);
    println(rows[0]);
    println(rows[1]);
    vector<bool> flags;
    flags.push(false);
    println(flags[0]);
}
)egg",
                  "2\nab\nz\nfalse\n");
}

TEST_CASE("V7-15 pop on an empty vector reports the call position", "[vm][iter7]") {
    const auto module = source_module(R"egg(fn main() {
    vector<int> xs = vector<int>[4];
    println(xs.pop());
    println(xs.pop());
}
)egg");
    const auto run = execute(module);
    expect_runtime_error_at(run, builtin_range(module, "main", bytecode::Builtin::VectorPop, 1));
    CHECK(run.output == "4\n");
}

TEST_CASE("V7-16 remove checks bounds", "[vm][iter7]") {
    for (const std::string index : {"2", "-1"}) {
        CAPTURE(index);
        const auto module = source_module("fn main() {\n    vector<int> xs = vector<int>[1, 2];\n"
                                          "    int x = xs.remove(" +
                                          index + ");\n}\n");
        const auto run = execute(module);
        expect_runtime_error_at(run,
                                builtin_range(module, "main", bytecode::Builtin::VectorRemove));
    }
}

TEST_CASE("V7-17 pop moves out an independent nested vector", "[vm][iter7]") {
    expect_output(R"egg(fn main() {
    vector<vector<int>> outer = vector<vector<int>>[vector<int>[1]];
    outer.push(outer[0]);
    vector<int> last = outer.pop();
    last.push(2);
    println(last.size);
    println(outer[0].size);
    println(outer.size);
}
)egg",
                  "2\n1\n1\n");
}

// ---------------------------------------------------------------- 7.4: индексные места хранения

TEST_CASE("V7-18 nested index assignment changes the element in place",
          "[vm][iter7]") {
    expect_output(R"egg(fn main() {
    vector<vector<int>> rows = vector<vector<int>>[vector<int>[1, 2], vector<int>[3, 4]];
    rows[0][1] = 9;
    println(rows[0][1]);
    println(rows[1][0]);
    rows[1] = vector<int>[7];
    println(rows[1].size);
}
)egg",
                  "9\n3\n1\n");
}

TEST_CASE("V7-19 assignment path is resolved again after the right side",
          "[vm][iter7]") {
    SECTION("[10, 20] becomes [20]") {
        expect_output(R"egg(fn main() {
    vector<int> xs = vector<int>[10, 20];
    xs[0] = xs.pop();
    println(xs.size);
    println(xs[0]);
}
)egg",
                      "1\n20\n");
    }
    SECTION("[10] fails on the write, pop has already happened") {
        const auto module = source_module(R"egg(fn main() {
    vector<int> xs = vector<int>[10];
    xs[0] = xs.pop();
    println(xs.size);
}
)egg");
        const auto run = execute(module);
        expect_runtime_error_at(run, instruction_range(module, "main", bytecode::Opcode::WritePlace));
        CHECK(run.output.empty());
    }
}

TEST_CASE("V7-20 index expression is evaluated exactly once", "[vm][iter7]") {
    expect_output(R"egg(fn pick(int i) -> int {
    println(i);
    return i;
}
fn main() {
    vector<vector<int>> rows = vector<vector<int>>[vector<int>[0, 0], vector<int>[0, 0]];
    rows[pick(1)][pick(0)] = pick(5);
    println(rows[1][0]);
    rows[pick(0)].push(pick(8));
    println(rows[0].size);
}
)egg",
                  "1\n0\n5\n5\n0\n8\n3\n");
}

TEST_CASE("V7-21 reading or writing out of bounds reports the index position",
          "[vm][iter7]") {
    SECTION("Read past the end") {
        const auto module = source_module(R"egg(fn main() {
    vector<int> xs = vector<int>[1];
    println(xs[1]);
}
)egg");
        const auto run = execute(module);
        expect_runtime_error_at(run, instruction_range(module, "main", bytecode::Opcode::IndexPlace));
    }
    SECTION("Negative index on write") {
        const auto module = source_module(R"egg(fn main() {
    vector<int> xs = vector<int>[1];
    xs[-1] = 2;
}
)egg");
        const auto run = execute(module);
        expect_runtime_error_at(run, instruction_range(module, "main", bytecode::Opcode::IndexPlace));
    }
}

TEST_CASE("V7-22 self-assignment and overlapping paths keep the right side",
          "[vm][iter7]") {
    expect_output(R"egg(fn main() {
    vector<vector<int>> v = vector<vector<int>>[vector<int>[1, 2]];
    v = v;
    v.push(v[0]);
    v[1][0] = v[0][1];
    v[0] = v[1];
    println(v[0][0]);
    println(v[0][1]);
    println(v.size);
}
)egg",
                  "2\n2\n2\n");
}

TEST_CASE("V7-23 arguments and results are independent copies", "[vm][iter7]") {
    expect_output(R"egg(fn grow(vector<int> xs) -> vector<int> {
    xs.push(99);
    return xs;
}
fn main() {
    vector<int> original = vector<int>[1];
    vector<int> grown = grow(original);
    println(original.size);
    println(grown.size);
    println(grown[1]);
}
)egg",
                  "1\n2\n99\n");
}

// ---------------------------------------------------------------- общая приёмка итерации 7

TEST_CASE("V7-24 iteration acceptance: copy a nested vector, grow the copy, print both sizes",
          "[vm][iter7][acceptance]") {
    expect_output(R"egg(fn main() {
    vector<vector<int>> original = vector<vector<int>>[vector<int>[1, 2], vector<int>[3]];
    vector<vector<int>> copy = original;
    copy.push(vector<int>[4, 5, 6]);
    copy[0].push(7);
    println(original.size);
    println(copy.size);
    println(original[0].size);
    println(copy[0].size);
}
)egg",
                  "2\n3\n2\n3\n");
}

TEST_CASE("V7-25 many short-lived vectors run without leaks", "[vm][iter7][memory]") {
    // Под санитайзерами (EGG_SANITIZE=ON) LeakSanitizer проверяет, что блоки освобождаются.
    expect_output(R"egg(fn main() {
    int i = 0;
    int total = 0;
    while (i < 2000) {
        vector<vector<int>> rows = vector<vector<int>>[vector<int>[i], vector<int>[i, i]];
        vector<vector<int>> copy = rows;
        copy[1].push(1);
        total = total + copy[1].size - rows[1].size;
        rows.clear();
        i = i + 1;
    }
    println(total);
}
)egg",
                  "2000\n");
}

TEST_CASE("V7-26 PRINT and PRINTLN reject non-text vectors", "[vm][iter7]") {
    auto module = source_module(R"egg(fn discard(vector<int> items) {}
fn main() {
    discard(vector<int>[1]);
}
)egg");
    auto &code = module.functions.at(module.entry).code;
    const auto call = std::find_if(code.begin(), code.end(), [](const auto &op) {
        return op.opcode == bytecode::Opcode::Call;
    });
    REQUIRE(call != code.end());
    call->opcode = bytecode::Opcode::Builtin;
    for (const auto builtin : {bytecode::Builtin::Print, bytecode::Builtin::Println}) {
        call->operand = static_cast<bytecode::Id>(builtin);
        CAPTURE(call->operand);
        const auto run = execute(module);
        expect_error_at(run, vm::ErrorKind::InvalidBytecode, call->range);
        CHECK(run.error->message == "PRINT and PRINTLN require int, bool, char or vector<char>");
        CHECK(run.output.empty());
    }
}

TEST_CASE("V7-27 MAKE_VECTOR checks the operand count and types", "[vm][iter7]") {
    auto module = source_module(R"egg(fn main() {
    vector<int> items = vector<int>[1];
}
)egg");
    auto &code = module.functions.at(module.entry).code;
    const auto make_vector = std::find_if(code.begin(), code.end(), [](const auto &op) {
        return op.opcode == bytecode::Opcode::MakeVector;
    });
    REQUIRE(make_vector != code.end());

    SECTION("the stack has fewer operands than the element count") {
        make_vector->second_operand = 2;
        const auto run = execute(module);
        expect_error_at(run, vm::ErrorKind::InvalidBytecode, make_vector->range);
        CHECK(run.error->message == "Not enough elements on the operand stack for MAKE_VECTOR");
    }
    SECTION("an operand has the wrong element type") {
        module.constants.at(0) = false;
        const auto run = execute(module);
        expect_error_at(run, vm::ErrorKind::InvalidBytecode, make_vector->range);
        CHECK(run.error->message == "Vector element type does not match");
    }
}
