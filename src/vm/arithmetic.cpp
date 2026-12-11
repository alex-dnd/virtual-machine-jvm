#include "machine.h"

#include <limits>
#include <set>
#include <tuple>
#include <utility>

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
    if (type == 3) {
        const auto right_value = pop_value();
        const auto left_value = pop_value();
        if (right_value.type() != 3 || left_value.type() != 3)
            invalid("Expected char operands");
        const auto right = right_value.as_char().ascii;
        const auto left = left_value.as_char().ascii;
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
    if (type >= 4) {
        const auto right = pop_value();
        const auto left = pop_value();
        if (right.type() != type || left.type() != type)
            invalid("Comparison operand type does not match");
        if (operation == Comparison::Equal)
            push(Value(equal_values(left, right)));
        else if (operation == Comparison::NotEqual)
            push(Value(!equal_values(left, right)));
        else
            invalid("Only equality is defined for this type");
        return;
    }
    if (type != 1)
        invalid("Invalid comparison type");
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

bool Machine::equal_values(const Value &left, const Value &right) const {
    std::vector<std::pair<const Value *, const Value *>> pending{{&left, &right}};
    std::set<std::tuple<std::size_t, std::uint64_t, std::size_t, std::uint64_t>> visited;
    while (!pending.empty()) {
        const auto [first, second] = pending.back();
        pending.pop_back();
        if (first->type() != second->type())
            return false;
        switch (first->type()) {
        case 1:
            if (first->as_int() != second->as_int())
                return false;
            continue;
        case 2:
            if (first->as_bool() != second->as_bool())
                return false;
            continue;
        case 3:
            if (first->as_char().ascii != second->as_char().ascii)
                return false;
            continue;
        default:
            break;
        }
        const auto type = first->type();
        if (type >= module_.types.size() ||
            (module_.types[type].kind != bytecode::TypeKind::Vector &&
             module_.types[type].kind != bytecode::TypeKind::Class))
            invalid("Equality requires a composite value");
        const auto first_id = first->buffer_id();
        const auto second_id = second->buffer_id();
        if (first_id.index == second_id.index && first_id.generation == second_id.generation)
            continue;
        if (!visited.emplace(first_id.index, first_id.generation, second_id.index,
                             second_id.generation)
                 .second)
            continue;
        const auto &first_members = first->members();
        const auto &second_members = second->members();
        if (first_members.size() != second_members.size())
            return false;
        for (std::size_t index = 0; index < first_members.size(); ++index)
            pending.emplace_back(&first_members[index], &second_members[index]);
    }
    return true;
}

} // namespace egg::vm::detail
