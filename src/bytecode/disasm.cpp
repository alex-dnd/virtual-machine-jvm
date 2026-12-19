// Дизассемблер и текстовое представление инструкций (задача 8.5).
// Формат текста: docs/asm-format.md; семантика инструкций: docs/bytecode-v0.1.md.

#include "egg/disasm.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace egg::bytecode {
namespace {

const char *opcode_name(Opcode opcode) {
    switch (opcode) {
    case Opcode::Const:
        return "CONST";
    case Opcode::Default:
        return "DEFAULT";
    case Opcode::LoadLocal:
        return "LOAD_LOCAL";
    case Opcode::StoreLocal:
        return "STORE_LOCAL";
    case Opcode::EndLocal:
        return "END_LOCAL";
    case Opcode::Drop:
        return "DROP";
    case Opcode::LocalPlace:
        return "LOCAL_PLACE";
    case Opcode::ThisPlace:
        return "THIS_PLACE";
    case Opcode::FieldPlace:
        return "FIELD_PLACE";
    case Opcode::IndexPlace:
        return "INDEX_PLACE";
    case Opcode::ReadPlace:
        return "READ_PLACE";
    case Opcode::WritePlace:
        return "WRITE_PLACE";
    case Opcode::MakeVector:
        return "MAKE_VECTOR";
    case Opcode::IAdd:
        return "IADD";
    case Opcode::ISub:
        return "ISUB";
    case Opcode::IMul:
        return "IMUL";
    case Opcode::IDiv:
        return "IDIV";
    case Opcode::IRem:
        return "IREM";
    case Opcode::INeg:
        return "INEG";
    case Opcode::Not:
        return "NOT";
    case Opcode::Compare:
        return "CMP";
    case Opcode::Jump:
        return "JUMP";
    case Opcode::JumpIfTrue:
        return "JUMP_IF_TRUE";
    case Opcode::JumpIfFalse:
        return "JUMP_IF_FALSE";
    case Opcode::Call:
        return "CALL";
    case Opcode::CallMethod:
        return "CALL_METHOD";
    case Opcode::Construct:
        return "CONSTRUCT";
    case Opcode::Return:
        return "RETURN";
    case Opcode::ReturnValue:
        return "RETURN_VALUE";
    case Opcode::Builtin:
        return "BUILTIN";
    case Opcode::ExitText:
        return "EXIT_TEXT";
    case Opcode::CharToInt:
        return "CHAR_TO_INT";
    case Opcode::IntToChar:
        return "INT_TO_CHAR";
    }
    return "?";
}

const char *builtin_name(Id builtin) {
    switch (static_cast<Builtin>(builtin)) {
    case Builtin::Print:
        return "PRINT";
    case Builtin::Println:
        return "PRINTLN";
    case Builtin::ReadInt:
        return "READ_INT";
    case Builtin::ReadLine:
        return "READ_LINE";
    case Builtin::VectorSize:
        return "VEC_SIZE";
    case Builtin::VectorEmpty:
        return "VEC_EMPTY";
    case Builtin::VectorPush:
        return "VEC_PUSH";
    case Builtin::VectorPop:
        return "VEC_POP";
    case Builtin::VectorRemove:
        return "VEC_REMOVE";
    case Builtin::VectorClear:
        return "VEC_CLEAR";
    }
    return "?";
}

const char *comparison_name(Id comparison) {
    switch (static_cast<Comparison>(comparison)) {
    case Comparison::Equal:
        return "EQ";
    case Comparison::NotEqual:
        return "NE";
    case Comparison::Less:
        return "LT";
    case Comparison::LessEqual:
        return "LE";
    case Comparison::Greater:
        return "GT";
    case Comparison::GreaterEqual:
        return "GE";
    }
    return "?";
}

std::string hex_byte(unsigned value) {
    constexpr char digits[] = "0123456789ABCDEF";
    std::string text{"\\x"};
    text += digits[(value >> 4) & 0xF];
    text += digits[value & 0xF];
    return text;
}

// Экранирование строк и имён: обратная косая черта, кавычка и управляющие байты.
std::string escape(std::string_view text) {
    std::string result;
    for (const char item : text) {
        const auto byte = static_cast<unsigned char>(item);
        switch (byte) {
        case '\\':
            result += "\\\\";
            break;
        case '"':
            result += "\\\"";
            break;
        case '\n':
            result += "\\n";
            break;
        case '\r':
            result += "\\r";
            break;
        case '\t':
            result += "\\t";
            break;
        case 0:
            result += "\\0";
            break;
        default:
            if (byte < 0x20 || byte == 0x7F)
                result += hex_byte(byte);
            else
                result += item;
            break;
        }
    }
    return result;
}

std::string quoted(std::string_view text) { return '"' + escape(text) + '"'; }

std::string char_text(std::uint8_t ascii) {
    if (ascii >= 0x20 && ascii < 0x7F && ascii != '\'' && ascii != '\\')
        return '\'' + std::string(1, static_cast<char>(ascii)) + '\'';
    return '\'' + escape(std::string(1, static_cast<char>(ascii))) + '\'';
}

std::string constant_text(const Constant &constant) {
    if (const auto *integer = std::get_if<std::int64_t>(&constant))
        return std::to_string(*integer);
    if (const auto *boolean = std::get_if<bool>(&constant))
        return *boolean ? "true" : "false";
    if (const auto *character = std::get_if<CharacterValue>(&constant))
        return char_text(character->ascii);
    return quoted(std::get<TextValue>(constant).ascii);
}

std::string string_at(const Module &module, Id id) {
    return id < module.strings.size() ? module.strings[id] : std::string{"?"};
}

std::string class_name(const Module &module, Id id) {
    return id < module.classes.size() ? escape(string_at(module, module.classes[id].name))
                                      : std::string{"?"};
}

std::string function_name(const Module &module, Id id) {
    if (id >= module.functions.size())
        return "?";
    const auto &function = module.functions[id];
    const auto name = escape(string_at(module, function.name));
    if (function.kind == FunctionKind::Method &&
        function.owner < module.classes.size())
        return class_name(module, function.owner) + "." + name;
    return name;
}

bool has_operand(Opcode opcode) {
    switch (opcode) {
    case Opcode::Const:
    case Opcode::Default:
    case Opcode::LoadLocal:
    case Opcode::StoreLocal:
    case Opcode::EndLocal:
    case Opcode::LocalPlace:
    case Opcode::FieldPlace:
    case Opcode::Jump:
    case Opcode::JumpIfTrue:
    case Opcode::JumpIfFalse:
    case Opcode::Call:
    case Opcode::CallMethod:
    case Opcode::Construct:
    case Opcode::Builtin:
    case Opcode::ExitText:
        return true;
    default:
        return false;
    }
}

bool has_second_operand(Opcode opcode) {
    return opcode == Opcode::MakeVector || opcode == Opcode::Compare;
}

bool is_jump(Opcode opcode) {
    return opcode == Opcode::Jump || opcode == Opcode::JumpIfTrue ||
           opcode == Opcode::JumpIfFalse;
}

std::string jump_target(Id target, const std::vector<std::string> &labels) {
    if (target < labels.size() && !labels[target].empty())
        return labels[target];
    return std::to_string(target);
}

std::string operand_comment(const Module &module, const Function &function,
                            const Instruction &op) {
    switch (op.opcode) {
    case Opcode::Const:
        if (op.operand < module.constants.size())
            return constant_text(module.constants[op.operand]);
        return {};
    case Opcode::Default:
        return type_name(module, op.operand);
    case Opcode::LoadLocal:
    case Opcode::StoreLocal:
    case Opcode::EndLocal:
    case Opcode::LocalPlace:
        if (op.operand < function.slots.size())
            return type_name(module, function.slots[op.operand]);
        return {};
    case Opcode::MakeVector:
        return type_name(module, op.operand);
    case Opcode::Compare:
        return type_name(module, op.second_operand);
    case Opcode::Call:
    case Opcode::CallMethod:
        return function_name(module, op.operand);
    case Opcode::Construct:
        return class_name(module, op.operand);
    case Opcode::ExitText:
        if (op.operand < module.constants.size())
            return constant_text(module.constants[op.operand]);
        return {};
    default:
        return {};
    }
}

std::string instruction_line(const Module &module, const Function &function, Id index,
                             const std::vector<std::string> &labels) {
    const auto &op = function.code[index];
    std::string text = opcode_name(op.opcode);
    if (op.opcode == Opcode::Compare) {
        // CMP печатает сравнение и тип операндов.
        text += ' ';
        text += comparison_name(op.operand);
        text += ' ';
        text += std::to_string(op.second_operand);
    } else if (op.opcode == Opcode::MakeVector) {
        text += ' ';
        text += std::to_string(op.operand);
        text += ' ';
        text += std::to_string(op.second_operand);
    } else {
        if (has_operand(op.opcode)) {
            text += ' ';
            if (is_jump(op.opcode))
                text += jump_target(op.operand, labels);
            else if (op.opcode == Opcode::Builtin)
                text += builtin_name(op.operand);
            else
                text += std::to_string(op.operand);
        }
        if (has_second_operand(op.opcode)) {
            text += ' ';
            text += std::to_string(op.second_operand);
        }
    }
    const std::string comment = operand_comment(module, function, op);
    if (!comment.empty())
        text += " ; " + comment;
    return text;
}

} // namespace

std::string type_name(const Module &module, Id type) {
    if (type >= module.types.size())
        return "?";
    const auto &entry = module.types[type];
    switch (entry.kind) {
    case TypeKind::Void:
        return "void";
    case TypeKind::Int:
        return "int";
    case TypeKind::Bool:
        return "bool";
    case TypeKind::Char:
        return "char";
    case TypeKind::Vector:
        return "vector<" + type_name(module, entry.reference) + ">";
    case TypeKind::Class:
        return class_name(module, entry.reference);
    }
    return "?";
}

std::string instruction_text(const Module &module, const Function &function, Id index) {
    return instruction_line(module, function, index, {});
}

std::string disassemble(const Module &module) {
    std::string text;
    text += "; egg asm v1\n";
    text += "; disassembly of a .boiled v1 module\n\n";

    text += "; types\n";
    for (Id id = 0; id < module.types.size(); ++id) {
        const auto &entry = module.types[id];
        text += "type " + std::to_string(id) + ' ';
        switch (entry.kind) {
        case TypeKind::Void:
            text += "void";
            break;
        case TypeKind::Int:
            text += "int";
            break;
        case TypeKind::Bool:
            text += "bool";
            break;
        case TypeKind::Char:
            text += "char";
            break;
        case TypeKind::Vector:
            text += "vector " + std::to_string(entry.reference);
            break;
        case TypeKind::Class:
            text += "class " + std::to_string(entry.reference);
            break;
        }
        if (entry.kind == TypeKind::Vector || entry.kind == TypeKind::Class)
            text += " ; " + type_name(module, id);
        text += '\n';
    }

    if (!module.classes.empty()) {
        text += "\n; classes\n";
        for (Id id = 0; id < module.classes.size(); ++id) {
            const auto &cls = module.classes[id];
            text += "class " + std::to_string(id) + ' ' + quoted(string_at(module, cls.name)) +
                    " ctor ";
            text += cls.constructor == none ? std::string{"none"}
                                            : std::to_string(cls.constructor);
            text += '\n';
            for (Id field = 0; field < cls.fields.size(); ++field)
                text += "field " + std::to_string(field) + ' ' +
                        quoted(string_at(module, cls.fields[field].name)) + ' ' +
                        std::to_string(cls.fields[field].type) + " ; " +
                        type_name(module, cls.fields[field].type) + '\n';
            for (const Id method : cls.methods)
                text += "method " + std::to_string(method) + " ; " +
                        function_name(module, method) + '\n';
        }
    }

    if (!module.constants.empty()) {
        text += "\n; constants\n";
        for (Id id = 0; id < module.constants.size(); ++id) {
            const auto &constant = module.constants[id];
            text += "constant " + std::to_string(id) + ' ';
            if (std::holds_alternative<std::int64_t>(constant)) {
                text += "int " + std::to_string(std::get<std::int64_t>(constant));
            } else if (std::holds_alternative<bool>(constant)) {
                text += std::string{"bool "} + (std::get<bool>(constant) ? "true" : "false");
            } else if (std::holds_alternative<CharacterValue>(constant)) {
                text += "char " + std::to_string(std::get<CharacterValue>(constant).ascii);
            } else {
                text += "text " + quoted(std::get<TextValue>(constant).ascii);
            }
            text += '\n';
        }
    }

    text += "\n; functions\n";
    for (Id id = 0; id < module.functions.size(); ++id) {
        const auto &function = module.functions[id];
        text += "function " + std::to_string(id) + ' ' + quoted(string_at(module, function.name)) +
                ' ';
        switch (function.kind) {
        case FunctionKind::Global:
            text += "global";
            break;
        case FunctionKind::Method:
            text += "method";
            break;
        case FunctionKind::Constructor:
            text += "constructor";
            break;
        }
        text += ' ';
        text += function.owner == none ? std::string{"none"} : std::to_string(function.owner);
        text += ' ' + std::to_string(function.result) + ' ' +
                std::to_string(function.parameter_count);
        text += " ; " + function_name(module, id) + '\n';
        for (const Id slot : function.slots)
            text += "slot " + std::to_string(slot) + " ; " + type_name(module, slot) + '\n';

        std::vector<std::string> labels(function.code.size());
        for (const auto &op : function.code) {
            if (is_jump(op.opcode) && op.operand < labels.size())
                labels[op.operand] = "L" + std::to_string(op.operand);
        }
        for (Id pc = 0; pc < function.code.size(); ++pc) {
            if (!labels[pc].empty())
                text += labels[pc] + ":\n";
            text += std::to_string(pc) + ' ' + instruction_line(module, function, pc, labels) +
                    '\n';
        }
        text += '\n';
    }

    text += "entry " + std::to_string(module.entry);
    if (module.entry < module.functions.size())
        text += " ; " + function_name(module, module.entry);
    text += '\n';
    return text;
}

} // namespace egg::bytecode
