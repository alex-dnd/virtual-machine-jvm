// Векторы (задача 7.3): создание, значения по умолчанию и операции VEC_*.
// Контракт: docs/vm-values-and-heap.md, раздел «Общие операции Machine».

#include "machine.h"

#include <utility>

namespace egg::vm::detail {

namespace {

bool is_vector(const bytecode::Module &module, Id type) {
    return type < module.types.size() && module.types[type].kind == bytecode::TypeKind::Vector;
}

} // namespace

Value Machine::make_vector(Id type, std::vector<Value> elements) {
    if (!is_vector(module_, type))
        invalid("Vector type expected");
    const Id element = module_.types[type].reference;
    for (const auto &value : elements)
        if (value.type() != element)
            invalid("Vector element type does not match");
    return Value::compound(type, heap_, std::move(elements));
}

Value Machine::default_value(Id type) {
    switch (type) {
    case 1:
        return Value(std::int64_t{0});
    case 2:
        return Value(false);
    case 3:
        return Value(CharacterValue{0});
    default:
        if (is_vector(module_, type))
            return make_vector(type, {});
        invalid("Type has no default value");
    }
}

void Machine::vector_builtin(bytecode::Builtin builtin) {
    using bytecode::Builtin;
    switch (builtin) {
    case Builtin::VectorSize: {
        const auto place = pop_place();
        const auto &vector = resolve_read(place);
        if (!is_vector(module_, vector.type()))
            invalid("VEC_SIZE requires a vector");
        push(Value(static_cast<std::int64_t>(vector.members().size())));
        return;
    }
    case Builtin::VectorEmpty: {
        const auto place = pop_place();
        const auto &vector = resolve_read(place);
        if (!is_vector(module_, vector.type()))
            invalid("VEC_EMPTY requires a vector");
        push(Value(vector.members().empty()));
        return;
    }
    case Builtin::VectorPush: {
        auto value = pop_value();
        const auto place = pop_place();
        const auto &vector = resolve_read(place);
        if (!is_vector(module_, vector.type()))
            invalid("VEC_PUSH requires a vector");
        if (value.type() != module_.types[vector.type()].reference)
            invalid("VEC_PUSH element type does not match the vector type");
        resolve_write(place).members_mut().push_back(std::move(value));
        return;
    }
    case Builtin::VectorPop: {
        const auto place = pop_place();
        if (!is_vector(module_, resolve_read(place).type()))
            invalid("VEC_POP requires a vector");
        if (resolve_read(place).members().empty())
            throw Fault{ErrorKind::Runtime, "Cannot pop an empty vector"};
        auto &members = resolve_write(place).members_mut();
        auto result = std::move(members.back());
        members.pop_back();
        push(std::move(result));
        return;
    }
    case Builtin::VectorRemove: {
        const auto index = pop_int();
        const auto place = pop_place();
        const auto &vector = resolve_read(place);
        if (!is_vector(module_, vector.type()))
            invalid("VEC_REMOVE requires a vector");
        const auto &elements = vector.members();
        if (index < 0 || static_cast<std::uint64_t>(index) >= elements.size())
            throw Fault{ErrorKind::Runtime, "Vector index " + std::to_string(index) +
                                                " is out of bounds for size " +
                                                std::to_string(elements.size())};
        auto &members = resolve_write(place).members_mut();
        auto result = std::move(members[static_cast<std::size_t>(index)]);
        members.erase(members.begin() + static_cast<std::ptrdiff_t>(index));
        push(std::move(result));
        return;
    }
    case Builtin::VectorClear: {
        const auto place = pop_place();
        if (!is_vector(module_, resolve_read(place).type()))
            invalid("VEC_CLEAR requires a vector");
        resolve_write(place).members_mut().clear();
        return;
    }
    default:
        invalid("Unknown vector builtin");
    }
}

} // namespace egg::vm::detail
