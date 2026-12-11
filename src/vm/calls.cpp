// Вызовы конструкторов и методов (задача 8.3): кадры конструирования, поля по порядку,
// тело конструктора и выдача готового значения. Контракт: docs/vm-values-and-heap.md.

#include "machine.h"

#include <algorithm>
#include <utility>

namespace egg::vm::detail {

void Machine::push_method_frame(Id id, Place receiver, std::vector<Value> parameters) {
    const auto &fn = module_.functions[id];
    Frame next{id, 0, std::vector<std::optional<Value>>(fn.slots.size()), {},
               std::move(receiver)};
    for (std::size_t i = 0; i < parameters.size(); ++i)
        next.slots[i] = std::move(parameters[i]);
    frames_.push_back(CallFrame{CallFrame::Kind::Function, std::move(next), ConstructionFrame{}});
    if (trace_)
        trace_mark(">> enter", id, frames_.size() - 1);
}

void Machine::start_construction(Id class_id, std::vector<Value> arguments) {
    ConstructionFrame next{};
    next.class_id = class_id;
    next.arguments = std::move(arguments);
    if (frames_.back().kind == CallFrame::Kind::Construction) {
        const auto &parent = frames_.back().construction;
        next.function = parent.function;
        next.pc = parent.pc;
    } else {
        const auto &caller = frame();
        next.function = caller.function;
        next.pc = caller.pc == 0 ? 0 : caller.pc - 1;
    }
    next.object = make_empty_object(class_id);
    frames_.push_back(CallFrame{CallFrame::Kind::Construction, Frame{}, std::move(next)});
}

void Machine::construction_fields() {
    auto &current = frames_.back().construction;
    const auto &cls = module_.classes[current.class_id];
    while (current.next_field < cls.fields.size()) {
        const Id type = cls.fields[current.next_field].type;
        if (module_.types[type].kind == bytecode::TypeKind::Class) {
            // Поле класса инициализируется дочерним кадром конструирования.
            start_construction(module_.types[type].reference, {});
            return;
        }
        current.object->members_mut().push_back(default_value(type));
        ++current.next_field;
    }

    const Id constructor = cls.constructor;
    const std::size_t index = frames_.size() - 1;
    if (constructor == bytecode::none) {
        current.phase = ConstructionPhase::Result;
        return;
    }
    std::vector<Value> arguments = std::move(current.arguments);
    current.phase = ConstructionPhase::Body;
    push_method_frame(constructor, Place{PlaceRoot::Construction, index, 0, {}, false},
                      std::move(arguments));
}

std::optional<Diagnostic> Machine::construction_step() {
    auto &top = frames_.back().construction;
    const Id at_function = top.function;
    const Id at_pc = top.pc;
    const auto &fn = module_.functions[at_function];
    const auto problem = [&](ErrorKind kind, std::string message) {
        const auto &op = fn.code[at_pc];
        return Diagnostic{kind,           std::move(message),     module_.strings[op.source],
                          op.range,       module_.strings[fn.name], at_pc};
    };

    try {
        switch (top.phase) {
        case ConstructionPhase::Fields:
            construction_fields();
            return std::nullopt;
        case ConstructionPhase::Body:
            // Тело конструктора завершилось: остаётся выдать готовый объект.
            top.phase = ConstructionPhase::Result;
            return std::nullopt;
        case ConstructionPhase::Result: {
            Value result = std::move(*top.object);
            frames_.pop_back();
            if (frames_.empty())
                return problem(ErrorKind::InvalidBytecode, "Construction has no caller");
            if (frames_.back().kind == CallFrame::Kind::Construction) {
                auto &parent = frames_.back().construction;
                parent.object->members_mut().push_back(std::move(result));
                ++parent.next_field;
            } else {
                push(std::move(result));
            }
            return std::nullopt;
        }
        }
    } catch (Fault &fault) {
        return problem(fault.kind, std::move(fault.message));
    } catch (const HeapError &error) {
        return problem(ErrorKind::InvalidBytecode, error.what());
    }
    return std::nullopt;
}

void Machine::construct(Id class_id) {
    if (class_id >= module_.classes.size())
        invalid("Invalid class id");
    const auto &cls = module_.classes[class_id];
    const Id constructor = cls.constructor;
    const Id count = constructor == bytecode::none
                         ? 0
                         : module_.functions[constructor].parameter_count;
    if (count > frame().stack.size())
        invalid("Not enough constructor arguments");

    std::vector<Value> arguments;
    arguments.reserve(count);
    for (Id index = count; index > 0; --index) {
        auto value = pop_value();
        if (value.type() != module_.functions[constructor].slots[index - 1])
            invalid("Constructor argument type does not match the parameter type");
        arguments.push_back(std::move(value));
    }
    std::reverse(arguments.begin(), arguments.end());
    start_construction(class_id, std::move(arguments));
}

void Machine::call_method(Id id) {
    const auto &fn = module_.functions[id];
    if (fn.parameter_count > frame().stack.size())
        invalid("Not enough call arguments");

    std::vector<Value> arguments;
    arguments.reserve(fn.parameter_count);
    for (Id index = fn.parameter_count; index > 0; --index) {
        auto value = pop_value();
        if (value.type() != fn.slots[index - 1])
            invalid("Call argument type does not match the parameter type");
        arguments.push_back(std::move(value));
    }
    std::reverse(arguments.begin(), arguments.end());

    auto place = pop_place();
    // Путь проверяется заново: аргументы могли изменить вектор получателя.
    if (class_of(resolve_read(place)) != fn.owner)
        invalid("Method receiver class does not match the method owner");
    push_method_frame(id, std::move(place), std::move(arguments));
}

} // namespace egg::vm::detail
