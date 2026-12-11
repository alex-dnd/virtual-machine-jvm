// Места хранения (задача 7.4): корни путей, INDEX_PLACE, resolve_read и resolve_write.
// Контракт: docs/vm-values-and-heap.md, раздел «Места хранения».

#include "machine.h"

#include <algorithm>
#include <utility>

namespace egg::vm::detail {

std::optional<Value> &Machine::slot(std::size_t frame, Id id) {
    if (frame >= frames_.size() || frames_[frame].kind != CallFrame::Kind::Function)
        invalid("Invalid local place");
    auto &entry = frames_[frame].frame;
    if (id >= entry.slots.size())
        invalid("Invalid local place");
    return entry.slots[id];
}

const std::optional<Value> &Machine::slot(std::size_t frame, Id id) const {
    if (frame >= frames_.size() || frames_[frame].kind != CallFrame::Kind::Function)
        invalid("Invalid local place");
    const auto &entry = frames_[frame].frame;
    if (id >= entry.slots.size())
        invalid("Invalid local place");
    return entry.slots[id];
}

const Value &Machine::place_root(const Place &place) const {
    if (place.root == PlaceRoot::Local) {
        const auto &value = slot(place.frame, place.slot);
        if (!value)
            invalid("Local slot is not live");
        return *value;
    }
    // Корень Construction доступен, пока поля инициализированы и работает тело конструктора.
    if (place.frame >= frames_.size() ||
        frames_[place.frame].kind != CallFrame::Kind::Construction ||
        frames_[place.frame].construction.phase != ConstructionPhase::Body ||
        !frames_[place.frame].construction.object)
        invalid("Construction object is not available");
    return *frames_[place.frame].construction.object;
}

Value &Machine::place_root(const Place &place) {
    if (place.root == PlaceRoot::Local) {
        auto &value = slot(place.frame, place.slot);
        if (!value)
            invalid("Local slot is not live");
        return *value;
    }
    if (place.frame >= frames_.size() ||
        frames_[place.frame].kind != CallFrame::Kind::Construction ||
        frames_[place.frame].construction.phase != ConstructionPhase::Body ||
        !frames_[place.frame].construction.object)
        invalid("Construction object is not available");
    return *frames_[place.frame].construction.object;
}

// Проверяет, что значение — вектор, а индекс попадает в его текущие границы.
const Value &Machine::index_step(const Value &vector, std::int64_t index) const {
    if (vector.type() >= module_.types.size() ||
        module_.types[vector.type()].kind != bytecode::TypeKind::Vector)
        invalid("Index step requires a vector");
    const auto &elements = vector.members();
    if (index < 0 || static_cast<std::uint64_t>(index) >= elements.size())
        throw Fault{ErrorKind::Runtime, "Vector index " + std::to_string(index) +
                                            " is out of bounds for size " +
                                            std::to_string(elements.size())};
    return elements[static_cast<std::size_t>(index)];
}

const Value &Machine::resolve_read(const Place &place) const {
    const Value *current = &place_root(place);
    for (const auto &step : place.path) {
        if (const auto *index = std::get_if<IndexStep>(&step)) {
            current = &index_step(*current, index->index);
            continue;
        }
        const Id field = std::get<FieldStep>(step).field;
        if (current->type() >= module_.types.size() ||
            module_.types[current->type()].kind != bytecode::TypeKind::Class)
            invalid("Field step requires a class object");
        const Id cls = module_.types[current->type()].reference;
        if (field >= module_.classes[cls].fields.size() || field >= current->members().size())
            invalid("Field index is out of bounds");
        current = &current->members()[field];
    }
    return *current;
}

Value &Machine::resolve_write(const Place &place) {
    // Сначала все проверки без изменений: при ошибке ни один блок не отделяется.
    (void)resolve_read(place);
    // Затем от корня к цели отделяем общие блоки предков.
    Value *current = &place_root(place);
    for (const auto &step : place.path) {
        const std::size_t index = [&] {
            if (const auto *item = std::get_if<IndexStep>(&step))
                return static_cast<std::size_t>(item->index);
            return static_cast<std::size_t>(std::get<FieldStep>(step).field);
        }();
        current = &current->members_mut()[index];
    }
    return *current;
}

void Machine::store_local(Id id, Value value) {
    auto &target = slot(frames_.size() - 1, id);
    if (function().slots[id] != value.type())
        invalid("Value type does not match the slot type");
    target = std::move(value);
}

// INDEX_PLACE: P<vector<T>>, int -> P<T>. Индекс вычислен один раз и сохранён в пути.
void Machine::index_place() {
    const auto index = pop_int();
    auto place = pop_place();
    (void)index_step(resolve_read(place), index);
    place.path.emplace_back(IndexStep{index});
    place.whole_this = false;
    frame().stack.emplace_back(std::move(place));
}

// FIELD_PLACE: P<C>, field -> P<T>. Поле проверяется по текущему типу объекта.
void Machine::field_place(Id field) {
    auto place = pop_place();
    const auto &object = resolve_read(place);
    if (object.type() >= module_.types.size() ||
        module_.types[object.type()].kind != bytecode::TypeKind::Class)
        invalid("Field step requires a class object");
    const Id cls = module_.types[object.type()].reference;
    if (field >= module_.classes[cls].fields.size())
        invalid("Field index is out of bounds");
    place.path.emplace_back(FieldStep{field});
    place.whole_this = false;
    frame().stack.emplace_back(std::move(place));
}

// THIS_PLACE: — -> P<C>. Копия скрытого получателя, путь можно продлить полем или индексом.
void Machine::this_place() {
    if (!frame().receiver)
        invalid("THIS_PLACE requires a method receiver");
    auto place = *frame().receiver;
    place.whole_this = true;
    frame().stack.emplace_back(std::move(place));
}

// WRITE_PLACE: P<T>, T -> —. Правая часть уже вычислена; путь проверяется заново от корня.
void Machine::write_place() {
    auto value = pop_value();
    const auto place = pop_place();
    if (place.whole_this)
        invalid("Cannot assign the whole receiver");
    if (resolve_read(place).type() != value.type())
        invalid("Value type does not match the place type");
    resolve_write(place) = std::move(value);
}

void Machine::end_local(Id id) {
    const auto place = local(id);
    (void)place_root(place);
    const auto &stack = frame().stack;
    if (std::any_of(stack.begin(), stack.end(), [&place](const auto &item) {
            const auto *other = std::get_if<Place>(&item);
            return other && other->root == PlaceRoot::Local && other->frame == place.frame &&
                   other->slot == place.slot;
        }))
        invalid("Cannot end a slot while a place refers to it");
    slot(place.frame, place.slot).reset();
}

} // namespace egg::vm::detail
