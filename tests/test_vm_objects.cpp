// Сквозная приёмка объектной ВМ (итерация 8): значения классов, поля, this, конструкторы и методы.
// Сценарии — docs/vm-test-plan.md, раздел «Итерация 8». Пока 8.1–8.3 не влиты, тесты помечены
// [!mayfail]; после слияния 8.3 пометку нужно снять со всего файла.

#include "vm_helpers.h"

using namespace egg;
using namespace egg::vm_test;

namespace {

bytecode::Id class_named(const bytecode::Module &module, const std::string &name) {
    for (bytecode::Id id = 0; id < module.classes.size(); ++id)
        if (module.strings[module.classes[id].name] == name)
            return id;
    FAIL("class not found: " << name);
    return 0;
}

bytecode::Id method_of(const bytecode::Module &module, const std::string &owner,
                       const std::string &name) {
    const auto owner_id = class_named(module, owner);
    for (bytecode::Id id = 0; id < module.functions.size(); ++id) {
        const auto &function = module.functions[id];
        if (function.kind == bytecode::FunctionKind::Method && function.owner == owner_id &&
            module.strings[function.name] == name)
            return id;
    }
    FAIL("method not found: " << owner << '.' << name);
    return 0;
}

} // namespace

// ---------------------------------------------------------------- 8.1: значения классов

TEST_CASE("V8-01 copying an object gives independent fields", "[vm][iter8][!mayfail]") {
    expect_output(R"egg(class Counter {
    int value;
}
class Bag {
    vector<int> items;
    Counter counter;
}
fn main() {
    Counter a = Counter();
    Counter b = a;
    b.value = 42;
    println(a.value);
    println(b.value);

    Bag first = Bag();
    first.items.push(1);
    Bag second = first;
    second.items.push(2);
    second.counter.value = 7;
    println(first.items.size);
    println(second.items.size);
    println(first.counter.value);
}
)egg",
                  "0\n42\n1\n2\n0\n");
}

TEST_CASE("V8-02 object equality compares fields by value", "[vm][iter8][!mayfail]") {
    expect_output(R"egg(class Point {
    int x;
    int y;
    vector<char> name;
    constructor(int x, int y) {
        this.x = x;
        this.y = y;
        this.name = "p";
    }
}
fn main() {
    println(Point(1, 2) == Point(1, 2));
    println(Point(1, 2) == Point(2, 1));
    Point p = Point(3, 4);
    Point q = p;
    println(p == q);
    q.name.push('!');
    println(p != q);
}
)egg",
                  "true\nfalse\ntrue\ntrue\n");
}

TEST_CASE("V8-03 copying an object does not call the constructor", "[vm][iter8][!mayfail]") {
    expect_output(R"egg(class Loud {
    int id;
    constructor() {
        println(1);
    }
}
fn pass(Loud value) -> Loud {
    return value;
}
fn main() {
    Loud a = Loud();
    Loud b = a;
    Loud c = pass(b);
    vector<Loud> all = vector<Loud>[a, b, c];
    println(all.size);
}
)egg",
                  "1\n3\n");
}

// ---------------------------------------------------------------- 8.2: поля и this

TEST_CASE("V8-04 field assignment through a vector element changes the original",
          "[vm][iter8][!mayfail]") {
    expect_output(R"egg(class Node {
    int value;
}
fn main() {
    vector<Node> nodes = vector<Node>[Node(), Node()];
    int i = 1;
    nodes[i].value = 3;
    println(nodes[1].value);
    println(nodes[0].value);
    Node copy = nodes[1];
    copy.value = 100;
    println(nodes[1].value);
}
)egg",
                  "3\n0\n3\n");
}

TEST_CASE("V8-05 mixed paths through this, fields and indices", "[vm][iter8][!mayfail]") {
    expect_output(R"egg(class Cell {
    int value;
}
class Grid {
    vector<vector<Cell>> rows;

    fn init(int n) {
        int i = 0;
        while (i < n) {
            this.rows.push(vector<Cell>[Cell(), Cell()]);
            i = i + 1;
        }
    }

    fn set(int i, int j, int v) {
        this.rows[i][j].value = v;
    }
}
fn main() {
    Grid g = Grid();
    g.init(2);
    g.set(1, 0, 5);
    g.rows[0][1].value = 6;
    println(g.rows[1][0].value);
    println(g.rows[0][1].value);
    println(g.rows[0][0].value);
}
)egg",
                  "5\n6\n0\n");
}

TEST_CASE("V8-06 a stale path after a vector change reports the write position",
          "[vm][iter8][!mayfail]") {
    const auto module = source_module(R"egg(class Node {
    int value;
}
fn main() {
    vector<Node> nodes = vector<Node>[Node(), Node()];
    nodes[1].value = nodes.pop().value;
    println(1);
}
)egg");
    const auto run = execute(module);
    expect_runtime_error_at(run, instruction_range(module, "main", bytecode::Opcode::WritePlace));
    CHECK(run.output.empty());
}

TEST_CASE("V8-07 reading this as a value makes a copy", "[vm][iter8][!mayfail]") {
    expect_output(R"egg(class Node {
    int value;

    fn snapshot() -> Node {
        Node copy = this;
        this.value = this.value + 1;
        return copy;
    }
}
fn main() {
    Node n = Node();
    Node old = n.snapshot();
    println(old.value);
    println(n.value);
}
)egg",
                  "0\n1\n");
}

// ---------------------------------------------------------------- 8.3: конструкторы и методы

TEST_CASE("V8-08 a method on a vector element changes the element in place",
          "[vm][iter8][!mayfail]") {
    expect_output(R"egg(class Node {
    int value;

    fn increment() {
        this.value = this.value + 1;
    }
}
fn main() {
    vector<Node> nodes = vector<Node>[Node()];
    nodes[0].increment();
    nodes[0].increment();
    Node copy = nodes[0];
    copy.value = 100;
    println(nodes[0].value);
}
)egg",
                  "2\n");
}

TEST_CASE("V8-09 a temporary receiver lives for the whole call", "[vm][iter8][!mayfail]") {
    expect_output(R"egg(class Acc {
    vector<int> items;

    fn add_and_sum(int x) -> int {
        this.items.push(x);
        this.items.push(x);
        return this.items[0] + this.items[1];
    }
}
fn make() -> Acc {
    Acc a = Acc();
    a.items.push(100);
    return a;
}
fn main() {
    println(Acc().add_and_sum(4));
    println(make().add_and_sum(1));
}
)egg",
                  "8\n101\n");
}

TEST_CASE("V8-10 fields are initialized in order before the constructor body",
          "[vm][iter8][!mayfail]") {
    expect_output(R"egg(class Inner {
    int tag;
    constructor() {
        println(1);
        this.tag = 7;
    }
}
class Middle {
    Inner first;
    vector<Inner> none;
    Inner second;
    constructor() {
        println(2);
        println(this.first.tag + this.second.tag);
    }
}
class Outer {
    Middle middle;
    constructor() {
        println(3);
    }
}
fn main() {
    Outer o = Outer();
    println(o.middle.none.size);
    Outer d;
    println(d.middle.first.tag);
}
)egg",
                  "1\n1\n2\n14\n3\n0\n1\n1\n2\n14\n3\n7\n");
}

TEST_CASE("V8-11 an explicit constructor receives arguments in order", "[vm][iter8][!mayfail]") {
    expect_output(R"egg(class Pair {
    int first;
    int second;
    constructor(int a, int b) {
        this.first = a;
        this.second = b;
    }
}
fn say(int x) -> int {
    println(x);
    return x;
}
fn main() {
    Pair p = Pair(say(1), say(2));
    println(p.first);
    println(p.second);
}
)egg",
                  "1\n2\n1\n2\n");
}

TEST_CASE("V8-12 without an explicit constructor fields get default values",
          "[vm][iter8][!mayfail]") {
    expect_output(R"egg(class Plain {
    int number;
    bool flag;
    char letter;
    vector<int> items;
}
fn main() {
    Plain p = Plain();
    println(p.number);
    println(p.flag);
    println(p.letter == '\0');
    println(p.items.empty());
    Plain d;
    println(d == p);
}
)egg",
                  "0\nfalse\ntrue\ntrue\ntrue\n");
}

TEST_CASE("V8-13 recursion, methods and vectors work together", "[vm][iter8][!mayfail]") {
    expect_output(R"egg(class Tree {
    vector<int> values;
    vector<vector<int>> children;

    fn add(int parent, int value) -> int {
        int id = this.values.size;
        this.values.push(value);
        this.children.push(vector<int>[]);
        if (parent >= 0) {
            this.children[parent].push(id);
        }
        return id;
    }

    fn sum(int node) -> int {
        int total = this.values[node];
        int i = 0;
        while (i < this.children[node].size) {
            total = total + this.sum(this.children[node][i]);
            i = i + 1;
        }
        return total;
    }
}
fn main() {
    Tree t = Tree();
    int root = t.add(-1, 1);
    int left = t.add(root, 2);
    t.add(root, 3);
    t.add(left, 4);
    println(t.sum(root));
    println(t.sum(left));
}
)egg",
                  "10\n6\n");
}

TEST_CASE("V8-14 factorial_sum prints 153", "[vm][iter8][acceptance][!mayfail]") {
    expect_output(R"egg(class Counter {
    int value;

    fn add(int amount) {
        this.value = this.value + amount;
    }
}

fn factorial(int n) -> int {
    if (n <= 1) {
        return 1;
    }
    return n * factorial(n - 1);
}

fn main() {
    Counter counter = Counter();
    vector<int> numbers = vector<int>[1, 2, 3, 4, 5];

    int i = 0;
    while (i < numbers.size) {
        counter.add(factorial(numbers[i]));
        i = i + 1;
    }

    println(counter.value);
}
)egg",
                  "153\n");
}

TEST_CASE("V8-15 arena from the specification reuses a released slot",
          "[vm][iter8][acceptance][!mayfail]") {
    expect_output(R"egg(class Node {
    int value;
    int next;

    constructor() {
        this.next = -1;
    }
}

class NodeArena {
    vector<Node> slots;
    vector<int> next_free;
    int free_head;

    constructor() {
        this.free_head = -1;
    }

    fn alloc(Node value) -> int {
        if (this.free_head != -1) {
            int i = this.free_head;
            this.free_head = this.next_free[i];
            this.next_free[i] = -2;
            this.slots[i] = value;
            return i;
        }
        int i = this.slots.size;
        this.slots.push(value);
        this.next_free.push(-2);
        return i;
    }

    fn release(int i) {
        this.slots[i] = Node();
        this.next_free[i] = this.free_head;
        this.free_head = i;
    }

    fn get(int i) -> Node {
        return this.slots[i];
    }
}

fn main() {
    NodeArena arena = NodeArena();
    Node a = Node();
    a.value = 10;
    Node b = Node();
    b.value = 20;
    int ia = arena.alloc(a);
    int ib = arena.alloc(b);
    arena.slots[ia].next = ib;
    println(ia);
    println(ib);
    println(arena.get(ia).next);

    arena.release(ia);
    println(arena.get(ia).value);
    println(arena.get(ia).next);

    Node c = Node();
    c.value = 30;
    int ic = arena.alloc(c);
    println(ic);
    println(arena.get(ic).value);
    println(arena.slots.size);
    println(arena.free_head);
}
)egg",
                  "0\n1\n1\n0\n-1\n0\n30\n2\n-1\n");
}

TEST_CASE("V8-16 structural equality with repeatedly shared nested blocks",
          "[vm][iter8][!mayfail]") {
    expect_output(R"egg(class Box {
    vector<int> data;
    vector<vector<int>> nested;
}
fn make() -> Box {
    Box b = Box();
    b.data = vector<int>[1, 2];
    b.nested = vector<vector<int>>[vector<int>[3], vector<int>[3]];
    return b;
}
fn main() {
    Box shared = make();
    vector<Box> left = vector<Box>[shared, shared, shared];
    vector<vector<Box>> deep = vector<vector<Box>>[left, left];
    vector<vector<Box>> built = vector<vector<Box>>[
        vector<Box>[make(), make(), make()], vector<Box>[make(), make(), make()]];
    println(deep == built);
    deep[0][2].nested[1].push(4);
    println(deep == built);
    println(left[2].nested[1].size);
}
)egg",
                  "true\nfalse\n1\n");
}

// ---------------------------------------------------------------- ошибки получателя

TEST_CASE("V8-17 receiver path that disappears during argument evaluation is a runtime error",
          "[vm][iter8][!mayfail]") {
    const auto module = source_module(R"egg(class Node {
    int value;

    fn consume(Node other) {
        println(other.value);
    }
}
fn main() {
    vector<Node> nodes = vector<Node>[Node()];
    nodes[0].consume(nodes.pop());
}
)egg");
    const auto run = execute(module);
    expect_runtime_error_at(run, instruction_range(module, "main", bytecode::Opcode::CallMethod));
    CHECK(run.output.empty()); // тело метода не запускалось
}

TEST_CASE("V8-18 receiver of a different class is invalid bytecode", "[vm][iter8][!mayfail]") {
    auto module = source_module(R"egg(class A {
    int x;
    fn hit(int v) {
        println(v);
    }
}
class B {
    int y;
    fn hit(int v) {
        println(v + 100);
    }
}
fn main() {
    A a = A();
    a.hit(1);
}
)egg");
    const auto call = instruction_range(module, "main", bytecode::Opcode::CallMethod);
    auto &code = module.functions.at(module.entry).code;
    const auto instruction = std::find_if(code.begin(), code.end(), [](const auto &op) {
        return op.opcode == bytecode::Opcode::CallMethod;
    });
    REQUIRE(instruction != code.end());
    REQUIRE(instruction->operand == method_of(module, "A", "hit"));
    instruction->operand = method_of(module, "B", "hit"); // та же сигнатура, другой класс

    const auto run = execute(module); // execute проверяет, что загрузчик принимает файл
    REQUIRE(run.error);
    CHECK(run.error->kind == vm::ErrorKind::InvalidBytecode);
    CHECK(run.error->range.begin.line == call.begin.line);
    CHECK(run.error->range.begin.column == call.begin.column);
    CHECK(run.output.empty());
}
