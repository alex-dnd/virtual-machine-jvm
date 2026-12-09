#include "machine.h"

#include <charconv>
#include <istream>
#include <ostream>
#include <string_view>

namespace egg::vm::detail {

std::int64_t Machine::read_int() {
    std::string line;
    if (!std::getline(input_, line))
        throw Fault{ErrorKind::Runtime, input_.eof() ? "End of input" : "Input read failed"};
    if (!input_.eof() && !line.empty() && line.back() == '\r')
        line.pop_back();
    const auto begin = line.find_first_not_of(" \t");
    if (begin == std::string::npos)
        throw Fault{ErrorKind::Runtime, "Expected an int64 input line"};
    auto text = std::string_view(line).substr(begin, line.find_last_not_of(" \t") - begin + 1);
    if (text.front() == '+') {
        text.remove_prefix(1);
        if (text.empty() || text.front() < '0' || text.front() > '9')
            throw Fault{ErrorKind::Runtime, "Expected an int64 input line"};
    }

    std::int64_t result = 0;
    const auto *end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, result);
    if (parsed.ec != std::errc{} || parsed.ptr != end)
        throw Fault{ErrorKind::Runtime, "Expected an int64 input line"};
    return result;
}

void Machine::builtin(bytecode::Builtin builtin) {
    using bytecode::Builtin;
    switch (builtin) {
    case Builtin::ReadInt:
        push(Value(read_int()));
        return;
    case Builtin::Print:
    case Builtin::Println: {
        const auto value = pop_value();
        if (value.type() == 1)
            output_ << std::to_string(value.as_int());
        else if (value.type() == 2)
            output_ << (value.as_bool() ? "true" : "false");
        else
            unsupported();
        if (builtin == Builtin::Println)
            output_.put('\n');
        if (!output_)
            throw Fault{ErrorKind::Runtime, "Output write failed"};
        return;
    }
    case Builtin::ReadLine:
    case Builtin::VectorSize:
    case Builtin::VectorEmpty:
    case Builtin::VectorPush:
    case Builtin::VectorPop:
    case Builtin::VectorRemove:
    case Builtin::VectorClear:
        unsupported();
    }
    invalid("Unknown builtin");
}

} // namespace egg::vm::detail
