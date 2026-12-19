#ifndef EGG_INTERNAL_VALUE_H
#define EGG_INTERNAL_VALUE_H

#include "egg/bytecode.h"

#include <cstddef>

namespace egg::vm::detail {

using bytecode::Id;

struct BufferId {
    std::size_t index;
    std::uint64_t generation;
};

class Heap;

class Value {
public:
    explicit Value(std::int64_t value);
    explicit Value(bool value);
    explicit Value(CharacterValue value);
    static Value compound(Id type, Heap &heap, std::vector<Value> members);

    Value(const Value &other);
    Value(Value &&other) noexcept;
    Value &operator=(const Value &other);
    Value &operator=(Value &&other) noexcept;
    ~Value();

    Id type() const noexcept;
    std::int64_t as_int() const;
    bool as_bool() const;
    CharacterValue as_char() const;
    BufferId buffer_id() const;
    const std::vector<Value> &members() const;
    std::vector<Value> &members_mut();

private:
    Value(Id type, Heap &heap, BufferId buffer) noexcept;

    Id type_;
    std::variant<std::int64_t, bool, CharacterValue, BufferId> data_;
    Heap *heap_ = nullptr;
};

} // namespace egg::vm::detail

#endif
