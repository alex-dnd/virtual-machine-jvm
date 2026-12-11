// Трассировка исполнения (задача 8.7): журнал в отдельный поток, без влияния на stdout.
// Формат строки: <отступ><функция> <pc>: <инструкция> | stack: [значения].

#include "machine.h"

#include "egg/disasm.h"

#include <ostream>
#include <string>
#include <string_view>

namespace egg::vm::detail {
namespace {

std::string escape(std::string_view text) {
    std::string result;
    for (const char item : text) {
        const auto byte = static_cast<unsigned char>(item);
        if (byte >= 0x20 && byte != 0x7F && item != '"' && item != '\\') {
            result += item;
        } else if (item == '"' || item == '\\') {
            result += '\\';
            result += item;
        } else {
            constexpr char digits[] = "0123456789ABCDEF";
            result += "\\x";
            result += digits[(byte >> 4) & 0xF];
            result += digits[byte & 0xF];
        }
    }
    return result;
}

std::string function_label(const bytecode::Module &module, Id id) {
    if (id >= module.functions.size())
        return "?";
    const auto &function = module.functions[id];
    const auto name = function.name < module.strings.size() ? escape(module.strings[function.name])
                                                            : std::string{"?"};
    if (function.kind == bytecode::FunctionKind::Method && function.owner < module.classes.size() &&
        module.classes[function.owner].name < module.strings.size())
        return escape(module.strings[module.classes[function.owner].name]) + "." + name;
    return name;
}

std::string value_text(const bytecode::Module &module, const Value &value) {
    switch (value.type()) {
    case 1:
        return std::to_string(value.as_int());
    case 2:
        return value.as_bool() ? "true" : "false";
    case 3: {
        const auto ascii = value.as_char().ascii;
        if (ascii >= 0x20 && ascii < 0x7F)
            return '\'' + std::string(1, static_cast<char>(ascii)) + '\'';
        return std::to_string(ascii);
    }
    default:
        break;
    }
    const Id type = value.type();
    if (type < module.types.size() && module.types[type].kind == bytecode::TypeKind::Vector) {
        if (type == 4) {
            std::string text;
            for (const auto &item : value.members())
                text += static_cast<char>(item.as_char().ascii);
            return '"' + escape(text) + '"';
        }
        return "vector";
    }
    return bytecode::type_name(module, type);
}

} // namespace

std::string Machine::trace_stack() const {
    std::string text{"["};
    const auto &stack = frames_.back().frame.stack;
    // До четырёх верхних значений в порядке от дна к вершине.
    const std::size_t first = stack.size() > 4 ? stack.size() - 4 : 0;
    if (first > 0)
        text += "...";
    for (std::size_t index = first; index < stack.size(); ++index) {
        if (index > first)
            text += ", ";
        if (const auto *value = std::get_if<Value>(&stack[index]))
            text += value_text(module_, *value);
        else
            text += "<place>";
    }
    text += ']';
    return text;
}

void Machine::trace_mark(std::string_view action, Id function, std::size_t depth) {
    *trace_ << std::string(depth * 2, ' ') << action << ' ' << function_label(module_, function)
            << '\n';
}

void Machine::trace_instruction(Id function, Id pc) {
    const auto &fn = module_.functions[function];
    *trace_ << std::string((frames_.size() - 1) * 2, ' ') << function_label(module_, function)
            << ' ' << pc << ": " << bytecode::instruction_text(module_, fn, pc)
            << " | stack: " << trace_stack() << '\n';
}

} // namespace egg::vm::detail
