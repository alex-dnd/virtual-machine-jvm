#include "machine.h"

#include <limits>

namespace egg::vm::detail {
namespace {

constexpr auto minimum = std::numeric_limits<std::int64_t>::min();
constexpr auto maximum = std::numeric_limits<std::int64_t>::max();

[[noreturn]] void overflow() { throw Fault{ErrorKind::Runtime, "Integer overflow"}; }

bool multiply_overflows(std::int64_t left, std::int64_t right) {
    if (left > 0)
        return right > maximum / left || right < minimum / left;
    if (left < 0) {
        if (right > 0)
            return left < minimum / right;
        if (right < 0)
            return left < maximum / right;
    }
    return false;
}

} // namespace

void Machine::arithmetic(Opcode opcode) {
    const auto right = pop_int();
    if (opcode == Opcode::INeg) {
        if (right == minimum)
            overflow();
        push(Value(-right));
        return;
    }

    const auto left = pop_int();
    switch (opcode) {
    case Opcode::IAdd:
        if ((right > 0 && left > maximum - right) || (right < 0 && left < minimum - right))
            overflow();
        push(Value(left + right));
        return;
    case Opcode::ISub:
        if ((right > 0 && left < minimum + right) || (right < 0 && left > maximum + right))
            overflow();
        push(Value(left - right));
        return;
    case Opcode::IMul:
        if (multiply_overflows(left, right))
            overflow();
        push(Value(left * right));
        return;
    case Opcode::IDiv:
    case Opcode::IRem:
        if (right == 0)
            throw Fault{ErrorKind::Runtime, "Division by zero"};
        if (left == minimum && right == -1)
            overflow();
        push(Value(opcode == Opcode::IDiv ? left / right : left % right));
        return;
    default:
        invalid("Invalid arithmetic opcode");
    }
}

void Machine::compare(Id comparison, Id type) {
    using bytecode::Comparison;
    const auto operation = static_cast<Comparison>(comparison);
    if (type == 2) {
        const bool right = pop_bool();
        const bool left = pop_bool();
        if (operation != Comparison::Equal && operation != Comparison::NotEqual)
            invalid("Invalid bool comparison");
        push(Value(operation == Comparison::Equal ? left == right : left != right));
        return;
    }
    if (type != 1)
        unsupported();
    const auto right = pop_int();
    const auto left = pop_int();
    switch (operation) {
    case Comparison::Equal:
        push(Value(left == right));
        return;
    case Comparison::NotEqual:
        push(Value(left != right));
        return;
    case Comparison::Less:
        push(Value(left < right));
        return;
    case Comparison::LessEqual:
        push(Value(left <= right));
        return;
    case Comparison::Greater:
        push(Value(left > right));
        return;
    case Comparison::GreaterEqual:
        push(Value(left >= right));
        return;
    }
    invalid("Unknown comparison operator");
}

} // namespace egg::vm::detail
