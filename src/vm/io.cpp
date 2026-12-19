#include "machine.h"

#include <charconv>
#include <istream>
#include <ostream>
#include <string>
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

std::string Machine::read_line() {
    std::string line;
    if (!std::getline(input_, line))
        throw Fault{ErrorKind::Runtime, input_.eof() ? "End of input" : "Input read failed"};
    // Окончание CRLF снимается вместе с LF; последняя строка без перевода сохраняется как есть.
    if (!input_.eof() && !line.empty() && line.back() == '\r')
        line.pop_back();
    for (const char byte : line)
        if (static_cast<unsigned char>(byte) > 0x7F)
            throw Fault{ErrorKind::Runtime, "Input is not ASCII"};
    return line;
}

// Текстовый литерал, read_line() и vector<char> используют один тип — предопределённый ID 4.
Value Machine::make_text(std::string_view ascii) {
    std::vector<Value> characters;
    characters.reserve(ascii.size());
    for (const char byte : ascii) {
        const auto code = static_cast<unsigned char>(byte);
        if (code > 0x7F)
            invalid("Text is not ASCII");
        characters.emplace_back(CharacterValue{code});
    }
    return make_vector(4, std::move(characters));
}

bool Machine::is_text(const Value &value) const {
    return value.type() == 4;
}

void Machine::write_value(const Value &value) {
    if (value.type() == 1) {
        output_ << std::to_string(value.as_int());
    } else if (value.type() == 2) {
        output_ << (value.as_bool() ? "true" : "false");
    } else if (value.type() == 3) {
        output_.put(static_cast<char>(value.as_char().ascii));
    } else if (is_text(value)) {
        std::string bytes;
        bytes.reserve(value.members().size());
        for (const auto &character : value.members()) {
            if (character.type() != 3)
                invalid("Text contains a non-char value");
            bytes.push_back(static_cast<char>(character.as_char().ascii));
        }
        output_.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    } else {
        invalid("PRINT and PRINTLN require int, bool, char or vector<char>");
    }
}

void Machine::builtin(bytecode::Builtin builtin) {
    using bytecode::Builtin;
    switch (builtin) {
    case Builtin::ReadInt:
        push(Value(read_int()));
        return;
    case Builtin::ReadLine:
        push(make_text(read_line()));
        return;
    case Builtin::Print:
    case Builtin::Println:
        write_value(pop_value());
        if (builtin == Builtin::Println)
            output_.put('\n');
        if (!output_)
            throw Fault{ErrorKind::Runtime, "Output write failed"};
        return;
    case Builtin::VectorSize:
    case Builtin::VectorEmpty:
    case Builtin::VectorPush:
    case Builtin::VectorPop:
    case Builtin::VectorRemove:
    case Builtin::VectorClear:
        vector_builtin(builtin);
        return;
    }
    invalid("Unknown builtin");
}

} // namespace egg::vm::detail
