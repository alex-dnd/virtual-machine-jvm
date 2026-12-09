#include "machine.h"

#include <algorithm>
#include <utility>

namespace egg::vm::detail {

void Machine::invalid(const char *message) { throw Fault{ErrorKind::InvalidBytecode, message}; }

void Machine::unsupported() {
    throw Fault{ErrorKind::Unsupported, "Instruction or value requires char, vector or class support"};
}

std::optional<Diagnostic> Machine::run() {
    push_frame(module_.entry, {});
    while (!frames_.empty()) {
        const auto &fn = function();
        const Id pc = frame().pc;
        const auto problem = [&](ErrorKind kind, std::string message, Id location) {
            const auto &op = fn.code[location];
            return Diagnostic{kind,     std::move(message),       module_.strings[op.source],
                              op.range, module_.strings[fn.name], location};
        };

        if (pc >= fn.code.size())
            return problem(ErrorKind::InvalidBytecode, "Control reached the end of the function",
                           static_cast<Id>(fn.code.size() - 1));

        ++frame().pc;
        try {
            step(fn.code[pc]);
        } catch (Fault &fault) {
            return problem(fault.kind, std::move(fault.message), pc);
        } catch (const HeapError &error) {
            return problem(ErrorKind::InvalidBytecode, error.what(), pc);
        } catch (const std::bad_variant_access &error) {
            return problem(ErrorKind::InvalidBytecode, error.what(), pc);
        }
    }
    return std::nullopt;
}

Operand Machine::pop() {
    auto &stack = frame().stack;
    if (stack.empty())
        invalid("Operand stack underflow");
    auto result = std::move(stack.back());
    stack.pop_back();
    return result;
}

Value Machine::pop_value() {
    auto item = pop();
    if (auto *value = std::get_if<Value>(&item))
        return std::move(*value);
    invalid("Expected a value on the operand stack");
}

Place Machine::pop_place() {
    const auto item = pop();
    if (const auto *place = std::get_if<Place>(&item))
        return *place;
    invalid("Expected a place on the operand stack");
}

std::int64_t Machine::pop_int() {
    const auto value = pop_value();
    if (value.type() == 1)
        return value.as_int();
    invalid("Expected int on the operand stack");
}

bool Machine::pop_bool() {
    const auto value = pop_value();
    if (value.type() == 2)
        return value.as_bool();
    invalid("Expected bool on the operand stack");
}

void Machine::push(Value value) { frame().stack.emplace_back(std::move(value)); }

std::optional<Value> &Machine::slot(const Place &place) {
    if (place.frame >= frames_.size() || place.slot >= frames_[place.frame].slots.size())
        invalid("Invalid local place");
    return frames_[place.frame].slots[place.slot];
}

Value &Machine::read(const Place &place) {
    auto &value = slot(place);
    if (!value)
        invalid("Local slot is not live");
    return *value;
}

void Machine::store(const Place &place, Value value) {
    auto &target = slot(place);
    const auto &fn = module_.functions[frames_[place.frame].function];
    if (fn.slots[place.slot] != value.type())
        invalid("Value type does not match the slot type");
    target = std::move(value);
}

void Machine::end_local(Id id) {
    const auto place = local(id);
    (void)read(place);
    const auto &stack = frame().stack;
    if (std::any_of(stack.begin(), stack.end(), [place](const auto &item) {
            const auto *other = std::get_if<Place>(&item);
            return other && other->frame == place.frame && other->slot == place.slot;
        }))
        invalid("Cannot end a slot while a place refers to it");
    slot(place).reset();
}

void Machine::push_frame(Id id, std::vector<Value> parameters) {
    const auto &fn = module_.functions[id];
    Frame next{id, 0, std::vector<std::optional<Value>>(fn.slots.size()), {}};
    for (std::size_t i = 0; i < parameters.size(); ++i)
        next.slots[i] = std::move(parameters[i]);
    frames_.push_back(std::move(next));
}

void Machine::call(Id id) {
    const auto &fn = module_.functions[id];
    if (fn.parameter_count > frame().stack.size())
        invalid("Not enough call arguments");

    std::vector<Value> arguments;
    arguments.reserve(fn.parameter_count);
    for (Id count = fn.parameter_count; count > 0; --count) {
        auto value = pop_value();
        if (value.type() != fn.slots[count - 1])
            invalid("Call argument type does not match the parameter type");
        arguments.push_back(std::move(value));
    }
    std::reverse(arguments.begin(), arguments.end());
    push_frame(id, std::move(arguments));
}

void Machine::finish(bool with_value) {
    const auto result = function().result;
    if (!with_value) {
        if (result != 0 || !frame().stack.empty())
            invalid("RETURN requires a void function and an empty operand stack");
        frames_.pop_back();
        return;
    }

    if (frames_.size() <= 1 || result == 0 || frame().stack.size() != 1)
        invalid("RETURN_VALUE requires one value and a caller");
    auto value = pop_value();
    if (value.type() != result)
        invalid("Returned value does not match the function type");
    frames_.pop_back();
    push(std::move(value));
}

void Machine::step(const Instruction &op) {
    const Id arg = op.operand;
    switch (op.opcode) {
    case Opcode::Const: {
        const auto &constant = module_.constants[arg];
        if (const auto *integer = std::get_if<std::int64_t>(&constant))
            push(Value(*integer));
        else if (const auto *boolean = std::get_if<bool>(&constant))
            push(Value(*boolean));
        else if (const auto *character = std::get_if<CharacterValue>(&constant))
            push(Value(*character));
        else
            unsupported();
        return;
    }
    case Opcode::Default:
        if (arg == 1)
            push(Value(std::int64_t{0}));
        else if (arg == 2)
            push(Value(false));
        else if (arg == 3)
            push(Value(CharacterValue{0}));
        else
            unsupported();
        return;
    case Opcode::LoadLocal:
        push(read(local(arg)));
        return;
    case Opcode::StoreLocal:
        store(local(arg), pop_value());
        return;
    case Opcode::EndLocal:
        end_local(arg);
        return;
    case Opcode::Drop:
        (void)pop_value();
        return;
    case Opcode::LocalPlace: {
        const auto place = local(arg);
        (void)read(place);
        frame().stack.emplace_back(place);
        return;
    }
    case Opcode::ReadPlace:
        push(read(pop_place()));
        return;
    case Opcode::WritePlace: {
        auto value = pop_value();
        const auto place = pop_place();
        (void)read(place);
        store(place, std::move(value));
        return;
    }
    case Opcode::IAdd:
    case Opcode::ISub:
    case Opcode::IMul:
    case Opcode::IDiv:
    case Opcode::IRem:
    case Opcode::INeg:
        arithmetic(op.opcode);
        return;
    case Opcode::Not:
        push(Value(!pop_bool()));
        return;
    case Opcode::Compare:
        compare(arg, op.second_operand);
        return;
    case Opcode::Jump:
        frame().pc = arg;
        return;
    case Opcode::JumpIfTrue:
    case Opcode::JumpIfFalse:
        if (pop_bool() == (op.opcode == Opcode::JumpIfTrue))
            frame().pc = arg;
        return;
    case Opcode::Call:
        call(arg);
        return;
    case Opcode::Return:
    case Opcode::ReturnValue:
        finish(op.opcode == Opcode::ReturnValue);
        return;
    case Opcode::Builtin:
        builtin(static_cast<bytecode::Builtin>(arg));
        return;
    case Opcode::ExitText:
        throw Fault{ErrorKind::Exit, std::get<TextValue>(module_.constants[arg]).ascii};
    case Opcode::ThisPlace:
    case Opcode::FieldPlace:
    case Opcode::IndexPlace:
    case Opcode::MakeVector:
    case Opcode::CallMethod:
    case Opcode::Construct:
        unsupported();
    }
    invalid("Unknown opcode");
}

} // namespace egg::vm::detail

namespace egg::vm {

std::optional<Diagnostic> run(const bytecode::Module &module, std::istream &input,
                              std::ostream &output) {
    return detail::Machine(module, input, output).run();
}

} // namespace egg::vm
