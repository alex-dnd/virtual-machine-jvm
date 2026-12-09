#include "value.h"

#include "heap.h"

#include <utility>

namespace egg::vm::detail {

Value::Value(std::int64_t value) : type_(1), data_(value) {}

Value::Value(bool value) : type_(2), data_(value) {}

Value::Value(CharacterValue value) : type_(3), data_(value) {}

Value::Value(Id type, Heap &heap, BufferId buffer) noexcept
    : type_(type), data_(buffer), heap_(&heap) {}

Value Value::compound(Id type, Heap &heap, std::vector<Value> members) {
    return Value(type, heap, heap.allocate(std::move(members)));
}

Value::Value(const Value &other) : type_(other.type_), data_(other.data_), heap_(other.heap_) {
    if (heap_)
        heap_->retain(buffer_id());
}

Value::Value(Value &&other) noexcept
    : type_(std::exchange(other.type_, 1)), data_(std::exchange(other.data_, std::int64_t{0})),
      heap_(std::exchange(other.heap_, nullptr)) {}

Value &Value::operator=(const Value &other) {
    if (this != &other)
        *this = Value(other);
    return *this;
}

Value &Value::operator=(Value &&other) noexcept {
    if (this != &other) {
        // Keep the previous block alive if the source is one of its members.
        Value replacement(std::move(other));
        std::swap(type_, replacement.type_);
        data_.swap(replacement.data_);
        std::swap(heap_, replacement.heap_);
    }
    return *this;
}

Value::~Value() {
    if (heap_)
        heap_->release(buffer_id());
}

Id Value::type() const noexcept { return type_; }

std::int64_t Value::as_int() const { return std::get<std::int64_t>(data_); }

bool Value::as_bool() const { return std::get<bool>(data_); }

CharacterValue Value::as_char() const { return std::get<CharacterValue>(data_); }

BufferId Value::buffer_id() const { return std::get<BufferId>(data_); }

const std::vector<Value> &Value::members() const {
    const auto id = buffer_id();
    return heap_->read(id);
}

std::vector<Value> &Value::members_mut() {
    const auto id = buffer_id();
    if (heap_->owners(id) > 1) {
        data_ = heap_->allocate(heap_->read(id));
        heap_->release(id);
    }
    return heap_->write_unique(buffer_id());
}

} // namespace egg::vm::detail
