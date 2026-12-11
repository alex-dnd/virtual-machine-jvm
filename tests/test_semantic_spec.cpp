// Спецификационные тесты этапа семантики (С5): сценарии из docs/semantic-test-plan.md.
#include "semantic_helpers.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <variant>

using egg::SemanticError;

namespace {

const std::string kSource = "test.egg";

test::Analyzed analyze_source(const std::string &source) {
    return test::analyze(source, kSource);
}

const egg::SemanticDiagnostic &require_error(const test::Analyzed &a, SemanticError code) {
    REQUIRE_FALSE(a.ok());
    REQUIRE(a.error().code == code);
    REQUIRE(a.error().source_name == kSource);
    return a.error();
}

void require_at(const egg::SemanticDiagnostic &d, std::size_t line, std::size_t column) {
    CHECK(d.range.begin.line == line);
    CHECK(d.range.begin.column == column);
}

} // namespace

TEST_CASE("Семантика: демонстрационный пример этапа", "[semantic][spec]") {
    const auto a = analyze_source(R"egg(fn main() {
    int x = next(41);
    println(x + 0);
}
fn next(int x) -> int {
    return x + 1;
}
)egg");
    REQUIRE(a.ok());
    const auto &info = a.info();

    // Две разрешённые цели в main: next(41) → next, println(...) → Println.
    const auto &program = a.program();
    const auto &main_fn = std::get<egg::ast::FunctionDecl>(program.declarations[0]);
    const auto &next_fn = std::get<egg::ast::FunctionDecl>(program.declarations[1]);

    const auto &decl = std::get<egg::ast::VariableDecl>(main_fn.body.statements[0]->value);
    const auto &next_call = std::get<egg::ast::CallExpr>(decl.initializer->value);
    REQUIRE(info.calls.count(&next_call) == 1);
    CHECK(std::get<const egg::ast::FunctionDecl *>(info.calls.at(&next_call)) == &next_fn);

    const auto &stmt = std::get<egg::ast::ExpressionStmt>(main_fn.body.statements[1]->value);
    const auto &println_call = std::get<egg::ast::CallExpr>(stmt.expression->value);
    REQUIRE(info.calls.count(&println_call) == 1);
    CHECK(std::get<egg::BuiltinFunction>(info.calls.at(&println_call)) ==
          egg::BuiltinFunction::Println);
    CHECK(info.calls.size() == 2);

    // Оба сложения имеют тип int.
    const auto &sum_main = *println_call.arguments[0];
    REQUIRE(std::holds_alternative<egg::ast::BinaryExpr>(sum_main.value));
    CHECK(info.expression_types.at(&sum_main) == egg::SemanticType::Int);
    const auto &ret = std::get<egg::ast::ReturnStmt>(next_fn.body.statements[0]->value);
    CHECK(info.expression_types.at(ret.value.get()) == egg::SemanticType::Int);

    // Все обращения к x (и в main, и в next) получают слот 0.
    CHECK(info.local_slots.at(&decl.name) == 0);
    CHECK(info.local_slots.at(&next_fn.parameters[0].name) == 0);
    const auto &x_main = std::get<egg::ast::NameExpr>(
        std::get<egg::ast::BinaryExpr>(sum_main.value).left->value);
    CHECK(info.local_slots.at(&x_main.name) == 0);
    const auto &x_next = std::get<egg::ast::NameExpr>(
        std::get<egg::ast::BinaryExpr>(ret.value->value).left->value);
    CHECK(info.local_slots.at(&x_next.name) == 0);
}

TEST_CASE("Семантика: next(true) даёт диагностику до исполнения", "[semantic][spec]") {
    const auto a = analyze_source(R"egg(fn main() {
    int x = next(true);
    println(x + 0);
}
fn next(int x) -> int {
    return x + 1;
}
)egg");
    // Несовпадение типа аргумента — ошибка вызова (С3); диапазон — аргумент true.
    require_at(require_error(a, SemanticError::InvalidCall), 2, 18);
}

TEST_CASE("Семантика: повторный analyze даёт тот же результат", "[semantic][spec]") {
    const auto parsed = test::parse(R"egg(fn f(int x) -> int {
    return x;
}
fn main() {
    int value = f(1);
    println(value);
}
)egg", kSource);
    const auto &program = std::get<egg::ast::Program>(parsed);

    const auto first = egg::analyze(program);
    const auto second = egg::analyze(program);
    const auto *a = std::get_if<egg::SemanticInfo>(&first);
    const auto *b = std::get_if<egg::SemanticInfo>(&second);
    REQUIRE(a != nullptr);
    REQUIRE(b != nullptr);
    CHECK(a->expression_types == b->expression_types);
    CHECK(a->local_slots == b->local_slots);
    CHECK(a->calls == b->calls);
}

TEST_CASE("Семантика: повторное объявление функции запрещено", "[semantic][spec]") {
    const auto a = analyze_source("fn f() {}\nfn f() {}\nfn main() {}\n");
    require_at(require_error(a, SemanticError::DuplicateName), 2, 4);
}

TEST_CASE("Семантика: вызов необъявленной функции запрещён", "[semantic][spec]") {
    const auto a = analyze_source("fn main() {\n    f();\n}\n");
    require_at(require_error(a, SemanticError::UnknownName), 2, 5);
}

TEST_CASE("Семантика: повторное объявление локальной переменной запрещено",
          "[semantic][spec]") {
    const auto a = analyze_source("fn main() {\n    int x = 1;\n    bool x = true;\n}\n");
    require_at(require_error(a, SemanticError::DuplicateName), 3, 10);
}

TEST_CASE("Семантика: переменная из внутреннего блока не видна снаружи",
          "[semantic][spec]") {
    const auto a = analyze_source(R"egg(fn main() {
    if (true) {
        bool y = true;
    }
    println(y);
}
)egg");
    require_at(require_error(a, SemanticError::UnknownName), 5, 13);
}

TEST_CASE("Семантика: использование переменной до объявления запрещено",
          "[semantic][spec]") {
    const auto a = analyze_source("fn main() {\n    println(x);\n    int x = 1;\n}\n");
    require_at(require_error(a, SemanticError::UnknownName), 2, 13);
}

TEST_CASE("Семантика: вызов с неверным типом аргумента запрещён", "[semantic][spec]") {
    const auto a = analyze_source("fn f(int x) {}\nfn main() {\n    f(true);\n}\n");
    require_at(require_error(a, SemanticError::InvalidCall), 3, 7);
}

TEST_CASE("Семантика: вызов с лишним аргументом запрещён", "[semantic][spec]") {
    const auto a = analyze_source("fn f(int x) {}\nfn main() {\n    f(1, 2);\n}\n");
    require_error(a, SemanticError::InvalidCall);
}

TEST_CASE("Семантика: вызов без обязательного аргумента запрещён", "[semantic][spec]") {
    const auto a = analyze_source("fn f(int x) {}\nfn main() {\n    f();\n}\n");
    require_error(a, SemanticError::InvalidCall);
}

TEST_CASE("Семантика: присваивание несовместимого типа запрещено", "[semantic][spec]") {
    const auto a = analyze_source("fn main() {\n    int x = 1;\n    x = true;\n}\n");
    require_at(require_error(a, SemanticError::InvalidType), 3, 9);
}

TEST_CASE("Семантика: присваивание литералу запрещено", "[semantic][spec]") {
    const auto a = analyze_source("fn main() {\n    1 = 2;\n}\n");
    require_at(require_error(a, SemanticError::InvalidTarget), 2, 5);
}

TEST_CASE("Семантика: break вне цикла запрещён", "[semantic][spec]") {
    const auto a = analyze_source("fn main() {\n    break;\n}\n");
    require_at(require_error(a, SemanticError::InvalidControlFlow), 2, 5);
}

TEST_CASE("Семантика: break внутри цикла разрешён", "[semantic][spec]") {
    CHECK(analyze_source("fn main() {\n    while (true) {\n        break;\n    }\n}\n").ok());
}

TEST_CASE("Семантика: код после return проверяется", "[semantic][spec]") {
    // Недостижимый код не ошибка, но проходит статическую проверку.
    CHECK(analyze_source(R"egg(fn f() -> int {
    return 1;
    println(2);
}
fn main() {
    println(f());
}
)egg").ok());

    const auto a = analyze_source(R"egg(fn f() -> int {
    return 1;
    println(true + 1);
}
fn main() {
    println(f());
}
)egg");
    require_error(a, SemanticError::InvalidType);
}

TEST_CASE("Семантика: условие while должно быть bool", "[semantic][spec]") {
    const auto a = analyze_source("fn main() {\n    while (1) {}\n}\n");
    require_at(require_error(a, SemanticError::InvalidType), 2, 12);
}

TEST_CASE("Семантика: классы, конструктор, поля и методы", "[semantic][spec]") {
    const auto a = analyze_source(R"egg(class Counter {
    int value;
    constructor(int initial) { this.value = initial; }
    fn add(int amount) { this.value = this.value + amount; }
    fn get() -> int { return this.value; }
}
fn main() {
    Counter counter = Counter(1);
    counter.add(2);
    println(counter.get());
}
)egg");
    CHECK(a.ok());
}

TEST_CASE("Семантика: обращение к неизвестному полю отклоняется", "[semantic][spec]") {
    const auto a = analyze_source(R"egg(class Counter {
    int value;
    constructor() {}
    fn get() -> int { return this.missing; }
}
fn main() { Counter c = Counter(); }
)egg");
    require_error(a, SemanticError::UnknownName);
}

TEST_CASE("Семантика: вложение класса по значению требует ацикличных полей", "[semantic][spec]") {
    const auto a = analyze_source("class A { B b; } class B { A a; } fn main() {}");
    require_error(a, SemanticError::InvalidType);
}

TEST_CASE("Семантика: вектор разрывает цикл полей класса", "[semantic][spec]") {
    const auto a = analyze_source(R"egg(class Node {
    vector<Node> children;
}
fn main() {
    Node node = Node();
    node.children.push(Node());
}
)egg");
    CHECK(a.ok());
}

TEST_CASE("Семантика: конструктор без параметров нужен для значения по умолчанию",
          "[semantic][spec]") {
    const auto a = analyze_source(R"egg(class Required {
    constructor(int value) {}
}
fn main() { Required item; }
)egg");
    require_error(a, SemanticError::InvalidType);
}

TEST_CASE("Семантика: индексация, векторные методы и независимые типы", "[semantic][spec]") {
    const auto a = analyze_source(R"egg(fn main() {
    vector<vector<int>> rows = vector<vector<int>>[vector<int>[1]];
    rows[0].push(2);
    int value = rows[0][1];
    rows.remove(0);
    rows.clear();
}
)egg");
    CHECK(a.ok());
}

TEST_CASE("Семантика: индекс должен иметь тип int", "[semantic][spec]") {
    const auto a = analyze_source(
        "fn main() { vector<int> values = vector<int>[1]; int x = values[true]; }");
    require_error(a, SemanticError::InvalidType);
}

TEST_CASE("Семантика: размер вектора доступен только для чтения", "[semantic][spec]") {
    const auto a = analyze_source(
        "fn main() { vector<int> values = vector<int>[]; values.size = 1; }");
    require_error(a, SemanticError::InvalidTarget);
}

TEST_CASE("Семантика: char, текст и read_line имеют типы Egg", "[semantic][spec]") {
    const auto a = analyze_source(R"egg(fn main() {
    char letter = 'a';
    vector<char> text = "hello";
    vector<char> line = read_line();
    println(text);
}
)egg");
    CHECK(a.ok());
}

TEST_CASE("Семантика: char преобразуется в арифметике и при записи",
          "[semantic][spec]") {
    CHECK(analyze_source("fn main() { bool b = 'a' < 'z'; }").ok());
    CHECK(analyze_source("fn main() { char c = 'a' + 'b'; }").ok());
    require_error(analyze_source("fn main() { char c = 'a' + true; }"),
                  SemanticError::InvalidType);
    require_error(analyze_source("fn main() { take(65); } fn take(char c) {}"),
                  SemanticError::InvalidCall);
    require_error(analyze_source("fn main() {} fn letter() -> char { return 65; }"),
                  SemanticError::InvalidType);
}

TEST_CASE("Семантика: exit требует текстовый литерал", "[semantic][spec]") {
    CHECK(analyze_source("fn main() { exit(\"stop\"); }").ok());
    require_error(analyze_source(R"egg(fn main() {
    vector<char> text = "stop";
    exit(text);
}
)egg"), SemanticError::InvalidCall);
}

TEST_CASE("Семантика: exit завершает функцию с результатом", "[semantic][spec]") {
    CHECK(analyze_source(R"egg(fn fail() -> int {
    exit("failure");
}
fn main() {}
)egg").ok());
}

TEST_CASE("Семантика: имя read_line и встроенные операции зарезервированы",
          "[semantic][spec]") {
    require_error(analyze_source("fn main() {} fn read_line() {}"),
                  SemanticError::DuplicateName);
}

TEST_CASE("Семантика: вложенный путь через вектор и поля размечается как place",
          "[semantic][spec]") {
    auto a = analyze_source(R"egg(class Node {
    int value;
    vector<Node> children;
}
fn main() {
    Node root = Node();
    root.children.push(Node());
    root.children[0].value = 7;
    println(root.children[0].value);
}
)egg");
    REQUIRE(a.ok());

    const auto &main_fn = std::get<egg::ast::FunctionDecl>(
        a.program().declarations.back());
    const auto &assignment = std::get<egg::ast::AssignmentStmt>(
        main_fn.body.statements[2]->value);
    const auto &target = *assignment.target;
    REQUIRE(a.info().places.count(&target) == 1);

    const auto &field = std::get<egg::ast::MemberExpr>(target.value);
    REQUIRE(a.info().field_bindings.count(&field) == 1);
    CHECK(a.info().field_bindings.at(&field)->name.name == "value");
    CHECK(a.info().expression_types.at(&target) == egg::SemanticType::Int);
}

TEST_CASE("Семантика: примеры Node и арены из спецификации принимаются",
          "[semantic][spec]") {
    auto a = analyze_source(R"egg(class Node {
    int value;
    int next;
    constructor() { this.next = -1; }
}
class NodeArena {
    vector<Node> slots;
    vector<int> next_free;
    int free_head;

    constructor() { this.free_head = -1; }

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

    fn get(int i) -> Node { return this.slots[i]; }
    fn set(int i, Node value) { this.slots[i] = value; }
}
fn main() {
    NodeArena arena = NodeArena();
    int i = arena.alloc(Node());
    arena.set(i, Node());
    println(arena.get(i).value);
}
)egg");
    CHECK(a.ok());
}

TEST_CASE("Семантика: одинаковые имена полей разрешаются по классу получателя",
          "[semantic][spec]") {
    auto a = analyze_source(R"egg(class Left {
    int value;
}
class Right {
    bool value;
}
fn main() {
    Left left = Left();
    Right right = Right();
    left.value = 1;
    right.value = true;
}
)egg");
    CHECK(a.ok());
}

TEST_CASE("Семантика: разные классы несовместимы даже при одинаковой структуре",
          "[semantic][spec]") {
    auto a = analyze_source(R"egg(class Left { int value; }
class Right { int value; }
fn take(Left value) {}
fn main() { take(Right()); }
)egg");
    require_error(a, SemanticError::InvalidCall);
}

TEST_CASE("Семантика: тип поля требует конструктора без аргументов", "[semantic][spec]") {
    const auto a = analyze_source(R"egg(class Holder { Item field; }
class Item { constructor(int value) {} }
fn main() {}
)egg");
    require_at(require_error(a, SemanticError::InvalidType), 1, 16);
}

TEST_CASE("Семантика: методы и поля делят пространство имён класса", "[semantic][spec]") {
    const auto a = analyze_source("class Item { int value; fn value() {} } fn main() {}");
    require_error(a, SemanticError::DuplicateName);
}

TEST_CASE("Семантика: поля временных значений и сам this нельзя перезаписать",
          "[semantic][spec]") {
    SECTION("поле результата конструктора") {
        const auto a = analyze_source("class Item { int field; } fn main() { Item().field = 1; }");
        require_error(a, SemanticError::InvalidTarget);
    }
    SECTION("поле элемента временного вектора") {
        const auto a = analyze_source(R"egg(class Item { int field; }
fn main() { vector<Item>[Item()][0].field = 1; }
)egg");
        require_error(a, SemanticError::InvalidTarget);
    }
    SECTION("весь получатель метода") {
        const auto a = analyze_source(R"egg(class Item { fn replace() { (this) = Item(); } }
fn main() {}
)egg");
        require_error(a, SemanticError::InvalidTarget);
    }
}

TEST_CASE("Семантика: равенство разрешено для значений одного составного типа",
          "[semantic][spec]") {
    CHECK(analyze_source(R"egg(class Item { int field; }
fn main() {
    bool same_item = Item() == Item();
    bool same_vector = vector<vector<Item>>[] == vector<vector<Item>>[];
}
)egg").ok());
    require_error(analyze_source(R"egg(fn main() {
    bool different = vector<vector<int>>[] == vector<vector<char>>[];
}
)egg"), SemanticError::InvalidType);
}

TEST_CASE("Семантика: цель метода и конструктора доступна генератору", "[semantic][spec]") {
    const auto a = analyze_source(R"egg(class Item { fn clone() -> Item { return this; } }
fn main() { Item().clone(); }
)egg");
    REQUIRE(a.ok());
    const auto &cls = std::get<egg::ast::ClassDecl>(a.program().declarations.front());
    const auto &method = std::get<egg::ast::FunctionDecl>(cls.members.front());
    const auto &main = std::get<egg::ast::FunctionDecl>(a.program().declarations.back());
    const auto &stmt = std::get<egg::ast::ExpressionStmt>(main.body.statements.front()->value);
    const auto &call = std::get<egg::ast::CallExpr>(stmt.expression->value);
    const auto &member = std::get<egg::ast::MemberExpr>(call.callee->value);
    const auto &construct = std::get<egg::ast::CallExpr>(member.receiver->value);
    CHECK(a.info().calls.at(&call) == egg::CallTarget{&method});
    CHECK(a.info().calls.at(&construct) == egg::CallTarget{&cls});
    CHECK(a.info().places.count(member.receiver.get()) == 0);
    CHECK(a.info().expression_types.at(stmt.expression.get()).class_decl() == &cls);
}
