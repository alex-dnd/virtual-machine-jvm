#include "heap.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

using egg::vm::detail::BufferId;
using egg::vm::detail::Heap;
using egg::vm::detail::HeapError;
using egg::vm::detail::Value;

namespace {

constexpr egg::bytecode::Id vector_of_int = 5;
constexpr egg::bytecode::Id vector_of_vector = 6;

std::vector<Value> ints(std::initializer_list<std::int64_t> values) {
    std::vector<Value> result;
    for (const auto value : values)
        result.emplace_back(value);
    return result;
}

} // namespace

TEST_CASE("H-01 a freed record is reused with a new generation", "[heap]") {
    Heap heap;
    const BufferId first = heap.allocate(ints({1}));
    const BufferId second = heap.allocate(ints({2}));
    CHECK(first.index != second.index);
    CHECK(first.generation == 1);

    heap.release(first);
    const BufferId reused = heap.allocate(ints({3}));
    CHECK(reused.index == first.index);
    CHECK(reused.generation == first.generation + 1);
    CHECK(heap.read(reused).at(0).as_int() == 3);
    CHECK(heap.read(second).at(0).as_int() == 2);

    heap.release(reused);
    heap.release(second);
}

TEST_CASE("H-02 access through a stale identifier is rejected", "[heap]") {
    Heap heap;
    const BufferId old = heap.allocate(ints({1, 2}));
    heap.release(old);
    CHECK_THROWS_AS(heap.read(old), HeapError);
    CHECK_THROWS_AS(heap.owners(old), HeapError);

    const BufferId fresh = heap.allocate(ints({7}));
    REQUIRE(fresh.index == old.index);
    CHECK_THROWS_AS(heap.read(old), HeapError);
    CHECK_THROWS_AS(heap.retain(old), HeapError);
    CHECK_THROWS_AS(heap.write_unique(old), HeapError);
    CHECK(heap.read(fresh).at(0).as_int() == 7);
    heap.release(fresh);
}

TEST_CASE("H-03 a suitable freed buffer keeps its capacity", "[heap]") {
    Heap heap;
    const BufferId big = heap.allocate(ints({1, 2, 3, 4, 5, 6, 7, 8}));
    const auto capacity = heap.read(big).capacity();
    REQUIRE(capacity >= 8);
    heap.release(big);

    const BufferId small = heap.allocate(ints({9, 10}));
    CHECK(small.index == big.index);
    CHECK(heap.read(small).size() == 2);
    CHECK(heap.read(small).capacity() == capacity);
    heap.release(small);
}

TEST_CASE("Freed records are reused in reverse release order", "[heap]") {
    Heap heap;
    const auto first = heap.allocate(ints({1}));
    const auto second = heap.allocate(ints({2}));

    const auto old_capacity = heap.read(second).capacity();
    heap.release(first);
    heap.release(second);

    std::vector<Value> larger(old_capacity + 1, Value(std::int64_t{3}));
    const auto expected_size = larger.size();
    const auto replacement = heap.allocate(std::move(larger));
    const auto empty = heap.allocate({});
    CHECK(replacement.index == second.index);
    CHECK(heap.read(replacement).size() == expected_size);
    CHECK(heap.read(replacement).back().as_int() == 3);
    CHECK(empty.index == first.index);
    CHECK(heap.read(empty).empty());
    heap.release(empty);
    heap.release(replacement);
}

TEST_CASE("Access rejects heap indices outside the pool", "[heap]") {
    Heap heap;
    const BufferId invalid{0, 1};

    CHECK_THROWS_AS(heap.read(invalid), HeapError);
    CHECK_THROWS_AS(heap.write_unique(invalid), HeapError);
    CHECK_THROWS_AS(heap.owners(invalid), HeapError);
    CHECK_THROWS_AS(heap.retain(invalid), HeapError);
}

TEST_CASE("H-04 owners are counted and write_unique needs a single owner", "[heap]") {
    Heap heap;
    const BufferId id = heap.allocate(ints({1}));
    CHECK(heap.owners(id) == 1);
    heap.retain(id);
    CHECK(heap.owners(id) == 2);
    CHECK_THROWS_AS(heap.write_unique(id), HeapError);
    heap.release(id);
    CHECK(heap.owners(id) == 1);
    heap.write_unique(id).at(0) = Value(std::int64_t{5});
    CHECK(heap.read(id).at(0).as_int() == 5);
    heap.release(id);
}

TEST_CASE("H-05 copies share a block until the first write", "[heap]") {
    Heap heap;
    Value a = Value::compound(vector_of_int, heap, ints({1, 2}));
    Value b = a;
    CHECK(a.buffer_id().index == b.buffer_id().index);
    CHECK(heap.owners(a.buffer_id()) == 2);

    b.members_mut().at(0) = Value(std::int64_t{9});
    CHECK(a.members().at(0).as_int() == 1);
    CHECK(b.members().at(0).as_int() == 9);
    CHECK(a.buffer_id().index != b.buffer_id().index);
    CHECK(heap.owners(a.buffer_id()) == 1);
    CHECK(heap.owners(b.buffer_id()) == 1);
}

TEST_CASE("H-06 destroying the last owner frees nested blocks", "[heap]") {
    Heap heap;
    BufferId inner_id{};
    BufferId outer_id{};
    {
        Value inner = Value::compound(vector_of_int, heap, ints({1, 2}));
        inner_id = inner.buffer_id();
        std::vector<Value> members;
        members.push_back(inner);
        members.push_back(std::move(inner));
        Value outer = Value::compound(vector_of_vector, heap, std::move(members));
        outer_id = outer.buffer_id();
        CHECK(heap.owners(inner_id) == 2);
    }
    CHECK_THROWS_AS(heap.read(outer_id), HeapError);
    CHECK_THROWS_AS(heap.read(inner_id), HeapError);
}

TEST_CASE("H-07 a deep chain is freed without recursion", "[heap]") {
    // Каскадное освобождение идёт через список ожидающих записей, а не через стек C++.
    Heap heap;
    BufferId innermost{};
    {
        Value chain = Value::compound(vector_of_int, heap, ints({0}));
        innermost = chain.buffer_id();
        for (int depth = 0; depth < 100000; ++depth) {
            std::vector<Value> members;
            members.push_back(std::move(chain));
            chain = Value::compound(vector_of_vector, heap, std::move(members));
        }
    }
    CHECK_THROWS_AS(heap.read(innermost), HeapError);
}

TEST_CASE("Value assignment replaces ownership and moves transfer it", "[heap]") {
    Heap heap;
    Value source = Value::compound(vector_of_int, heap, ints({1}));
    const auto shared = source.buffer_id();
    Value destination = Value::compound(vector_of_int, heap, ints({2}));
    const auto replaced = destination.buffer_id();

    destination = source;
    CHECK_THROWS_AS(heap.read(replaced), HeapError);
    CHECK(heap.owners(shared) == 2);

    Value moved(std::move(source));
    CHECK(heap.owners(shared) == 2);
    destination = std::move(moved);
    CHECK(heap.owners(shared) == 1);
    CHECK(destination.members().at(0).as_int() == 1);

    source = Value(egg::CharacterValue{65});
    CHECK(source.type() == 3);
    CHECK(source.as_char().ascii == 65);
    CHECK_THROWS_AS(source.members_mut(), std::bad_variant_access);

    destination = Value(false);
    CHECK_THROWS_AS(heap.read(shared), HeapError);
}

TEST_CASE("Heap teardown destroys nested values held by live records", "[heap]") {
    Heap heap;
    std::vector<Value> members;
    members.push_back(Value::compound(vector_of_int, heap, ints({1})));
    const auto inner = members.front().buffer_id();
    const auto outer = heap.allocate(std::move(members));
    CHECK(heap.owners(inner) == 1);
    CHECK(heap.read(outer).front().members().front().as_int() == 1);
}
