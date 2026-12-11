#include "machine.h"

#include <algorithm>
#include <utility>

namespace egg::vm::detail {

void Machine::invalid(const char *message) { throw Fault{ErrorKind::InvalidBytecode, message}; }

std::optional<Diagnostic> Machine::run() {
    push_frame(module_.entry, {});
    while (!frames_.empty()) {
        if (frames_.back().kind == CallFrame::Kind::Construction) {
            if (auto diagnostic = construction_step())
                return diagnostic;
            continue;
        }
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

        if (trace_)
            trace_instruction(frame().function, pc);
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
    auto item = pop();
    if (auto *place = std::get_if<Place>(&item))
        return std::move(*place);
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

void Machine::push_frame(Id id, std::vector<Value> parameters) {
    const auto &fn = module_.functions[id];
    Frame next{id, 0, std::vector<std::optional<Value>>(fn.slots.size()), {}, std::nullopt};
    for (std::size_t i = 0; i < parameters.size(); ++i)
        next.slots[i] = std::move(parameters[i]);
    frames_.push_back(CallFrame{CallFrame::Kind::Function, std::move(next), ConstructionFrame{}});
    if (trace_)
        trace_mark(">> enter", id, frames_.size() - 1);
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
    const Id leaving = frame().function;
    const std::size_t leaving_depth = frames_.size() - 1;
    if (!with_value) {
        if (result != 0 || !frame().stack.empty())
            invalid("RETURN requires a void function and an empty operand stack");
        frames_.pop_back();
        if (trace_)
            trace_mark("<< leave", leaving, leaving_depth);
        return;
    }

    if (frames_.size() <= 1 || result == 0 || frame().stack.size() != 1)
        invalid("RETURN_VALUE requires one value and a caller");
    auto value = pop_value();
    if (value.type() != result)
        invalid("Returned value does not match the function type");
    frames_.pop_back();
    push(std::move(value));
    if (trace_)
        trace_mark("<< leave", leaving, leaving_depth);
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
        else if (const auto *text = std::get_if<TextValue>(&constant))
            push(make_text(text->ascii));
        else
            invalid("Invalid constant value");
        return;
    }
    case Opcode::Default:
        // Значение класса по умолчанию создаётся конструктором без параметров.
        if (module_.types[arg].kind == bytecode::TypeKind::Class)
            construct(module_.types[arg].reference);
        else
            push(default_value(arg));
        return;
    case Opcode::LoadLocal:
        push(place_root(local(arg)));
        return;
    case Opcode::StoreLocal:
        store_local(arg, pop_value());
        return;
    case Opcode::EndLocal:
        end_local(arg);
        return;
    case Opcode::Drop:
        (void)pop_value();
        return;
    case Opcode::LocalPlace: {
        auto place = local(arg);
        (void)place_root(place);
        frame().stack.emplace_back(std::move(place));
        return;
    }
    case Opcode::IndexPlace:
        index_place();
        return;
    case Opcode::ReadPlace:
        push(resolve_read(pop_place()));
        return;
    case Opcode::WritePlace:
        write_place();
        return;
    case Opcode::IAdd:
    case Opcode::ISub:
    case Opcode::IMul:
    case Opcode::IDiv:
    case Opcode::IRem:
    case Opcode::INeg:
        arithmetic(op.opcode);
        return;
    case Opcode::CharToInt: {
        const auto value = pop_value();
        if (value.type() != 3)
            invalid("Expected char on the operand stack");
        push(Value(static_cast<std::int64_t>(value.as_char().ascii)));
        return;
    }
    case Opcode::IntToChar: {
        const auto value = static_cast<std::uint64_t>(pop_int());
        push(Value(CharacterValue{static_cast<std::uint8_t>(value & 0x7F)}));
        return;
    }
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
    case Opcode::MakeVector: {
        if (op.second_operand > frame().stack.size())
            invalid("Not enough elements on the operand stack for MAKE_VECTOR");
        std::vector<Value> elements;
        elements.reserve(op.second_operand);
        for (Id index = 0; index < op.second_operand; ++index)
            elements.push_back(pop_value());
        std::reverse(elements.begin(), elements.end());
        push(make_vector(arg, std::move(elements)));
        return;
    }
    case Opcode::ThisPlace:
        this_place();
        return;
    case Opcode::FieldPlace:
        field_place(arg);
        return;
    case Opcode::CallMethod:
        call_method(arg);
        return;
    case Opcode::Construct:
        construct(arg);
        return;
    }
    invalid("Unknown opcode");
}

} // namespace egg::vm::detail

namespace egg::vm {

std::optional<Diagnostic> run(const bytecode::Module &module, std::istream &input,
                              std::ostream &output) {
    return detail::Machine(module, input, output).run();
}

std::optional<Diagnostic> run(const bytecode::Module &module, std::istream &input,
                              std::ostream &output, std::ostream *trace) {
    return detail::Machine(module, input, output, trace).run();
}

} // namespace egg::vm
