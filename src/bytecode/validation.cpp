#include "reader.h"

#include <string_view>
#include <unordered_set>

namespace egg::bytecode::detail {

void Decoder::invalid(Section section, std::string message) const {
    throw LoadDiagnostic{sections_[section].first, std::move(message), {}, {}};
}

void Decoder::validate_types() const {
    const auto &types = module_.types;
    if (types.size() < 5 || types[0].kind != TypeKind::Void || types[1].kind != TypeKind::Int ||
        types[2].kind != TypeKind::Bool || types[3].kind != TypeKind::Char ||
        types[4].kind != TypeKind::Vector || types[4].reference != 3)
        invalid(Types, "Missing or invalid predefined types");

    std::unordered_set<Id> elements;
    std::vector<bool> classes(module_.classes.size(), false);
    for (Id id = 4; id < types.size(); ++id) {
        const auto type = types[id];
        if (type.kind == TypeKind::Vector) {
            if (type.reference == 0 || type.reference >= id ||
                !elements.insert(type.reference).second)
                invalid(Types, "Invalid or duplicate vector type");
        } else if (type.kind == TypeKind::Class) {
            if (type.reference >= classes.size() || classes[type.reference])
                invalid(Types, "Invalid or duplicate class type");
            classes[type.reference] = true;
        } else {
            invalid(Types, "Duplicate primitive type");
        }
    }

    for (const auto seen : classes) {
        if (!seen)
            invalid(Types, "Class has no type record");
    }
}

void Decoder::validate_functions() const {
    std::unordered_set<std::string_view> globals;
    for (const auto &cls : module_.classes) {
        if (cls.name >= module_.strings.size() || module_.strings[cls.name].empty() ||
            !globals.insert(module_.strings[cls.name]).second)
            invalid(Classes, "Invalid or duplicate class name");
    }
    for (const auto &fn : module_.functions) {
        if (fn.name >= module_.strings.size() || module_.strings[fn.name].empty() ||
            fn.result >= module_.types.size() || fn.parameter_count > fn.slots.size())
            invalid(Functions, "Invalid function header");
        for (const auto type : fn.slots) {
            if (type == 0 || type >= module_.types.size())
                invalid(Functions, "Invalid slot type");
        }
        if (fn.kind == FunctionKind::Global) {
            if (fn.owner != none || !globals.insert(module_.strings[fn.name]).second)
                invalid(Functions, "Invalid owner or duplicate name for global function");
        } else {
            if (fn.owner >= module_.classes.size())
                invalid(Functions, "Invalid class owner");
            if (fn.kind == FunctionKind::Constructor &&
                (fn.result != 0 || module_.strings[fn.name] != "constructor"))
                invalid(Functions, "Invalid constructor signature");
        }
    }
}

bool Decoder::defaultable(Id type) const {
    const auto &entry = module_.types[type];
    if (entry.kind != TypeKind::Class)
        return type != 0;
    const auto ctor = module_.classes[entry.reference].constructor;
    return ctor == none || module_.functions[ctor].parameter_count == 0;
}

void Decoder::validate_classes() const {
    std::vector<bool> registered(module_.functions.size(), false);
    for (Id id = 0; id < module_.classes.size(); ++id) {
        const auto &cls = module_.classes[id];
        const auto register_member = [&](Id member, FunctionKind kind) {
            if (member >= module_.functions.size() || registered[member])
                invalid(Classes, "Invalid or duplicate class function reference");
            const auto &fn = module_.functions[member];
            if (fn.kind != kind || fn.owner != id)
                invalid(Classes, "Class function reference has an incompatible kind or owner");
            registered[member] = true;
        };
        if (cls.constructor != none)
            register_member(cls.constructor, FunctionKind::Constructor);
        std::unordered_set<std::string_view> names;
        for (const auto method : cls.methods) {
            register_member(method, FunctionKind::Method);
            if (!names.insert(module_.strings[module_.functions[method].name]).second)
                invalid(Classes, "Duplicate class member name");
        }
        for (const auto field : cls.fields) {
            if (field.name >= module_.strings.size() || module_.strings[field.name].empty() ||
                field.type == 0 || field.type >= module_.types.size())
                invalid(Classes, "Invalid field record");
            if (!names.insert(module_.strings[field.name]).second)
                invalid(Classes, "Duplicate class member name");
        }
    }
    for (Id id = 0; id < module_.functions.size(); ++id) {
        if (module_.functions[id].kind != FunctionKind::Global && !registered[id])
            invalid(Classes, "Missing class function reference");
    }

    std::vector<std::size_t> incoming(module_.classes.size(), 0);
    for (const auto &cls : module_.classes) {
        for (const auto field : cls.fields) {
            if (!defaultable(field.type))
                invalid(Classes, "Class field requires a constructor without arguments");
            const auto type = module_.types[field.type];
            if (type.kind == TypeKind::Class)
                ++incoming[type.reference];
        }
    }

    std::vector<Id> roots;
    for (Id id = 0; id < incoming.size(); ++id) {
        if (incoming[id] == 0)
            roots.push_back(id);
    }
    for (std::size_t i = 0; i < roots.size(); ++i) {
        for (const auto field : module_.classes[roots[i]].fields) {
            const auto type = module_.types[field.type];
            if (type.kind == TypeKind::Class && --incoming[type.reference] == 0)
                roots.push_back(type.reference);
        }
    }
    if (roots.size() != module_.classes.size())
        invalid(Classes, "Cycle in by-value class fields");
}

void Decoder::validate_instruction(Id function, Id pc) const {
    const auto &fn = module_.functions[function];
    const auto &op = fn.code[pc];
    const Id arg = op.operand;
    const auto check = [&](bool valid, const char *message) {
        if (!valid)
            throw LoadDiagnostic{code_offsets_[function][pc], message, function, pc};
    };

    switch (op.opcode) {
    case Opcode::Const:
        check(arg < module_.constants.size(), "Invalid constant reference");
        break;
    case Opcode::ExitText:
        check(arg < module_.constants.size() &&
                  std::holds_alternative<TextValue>(module_.constants[arg]),
              "EXIT_TEXT requires a text constant");
        break;
    case Opcode::Default:
        check(arg < module_.types.size() && defaultable(arg), "Type has no default value");
        break;
    case Opcode::LoadLocal:
    case Opcode::StoreLocal:
    case Opcode::EndLocal:
    case Opcode::LocalPlace:
        check(arg < fn.slots.size(), "Invalid local slot");
        break;
    case Opcode::ThisPlace:
        check(fn.kind != FunctionKind::Global, "THIS_PLACE outside a method or constructor");
        break;
    case Opcode::MakeVector:
        check(arg < module_.types.size() && module_.types[arg].kind == TypeKind::Vector,
              "MAKE_VECTOR requires a vector type");
        break;
    case Opcode::Compare: {
        const auto type = op.second_operand;
        const auto equal = arg == static_cast<Id>(Comparison::Equal) ||
                           arg == static_cast<Id>(Comparison::NotEqual);
        check(arg <= static_cast<Id>(Comparison::GreaterEqual) && type > 0 &&
                  type < module_.types.size() && (equal || type == 1 || type == 3),
              "Invalid comparison operator or type");
        break;
    }
    case Opcode::Jump:
    case Opcode::JumpIfTrue:
    case Opcode::JumpIfFalse:
        check(arg < fn.code.size(), "Jump target is outside its function");
        break;
    case Opcode::Call:
        check(arg < module_.functions.size() && arg != module_.entry &&
                  module_.functions[arg].kind == FunctionKind::Global,
              "CALL requires a global function other than main");
        break;
    case Opcode::CallMethod:
        check(arg < module_.functions.size() && module_.functions[arg].kind == FunctionKind::Method,
              "CALL_METHOD requires a method");
        break;
    case Opcode::Construct:
        check(arg < module_.classes.size(), "Invalid class reference");
        break;
    case Opcode::Builtin:
        check(arg <= static_cast<Id>(Builtin::VectorClear), "Unknown builtin");
        break;
    default:
        break;
    }
}

void Decoder::validate() const {
    validate_types();
    validate_functions();
    validate_classes();
    if (module_.entry >= module_.functions.size())
        invalid(Entry, "Invalid entry point reference");
    const auto &entry = module_.functions[module_.entry];
    if (entry.kind != FunctionKind::Global || module_.strings[entry.name] != "main" ||
        entry.result != 0 || entry.parameter_count != 0)
        invalid(Entry, "Entry point must be main() -> void");

    for (Id fn = 0; fn < module_.functions.size(); ++fn) {
        for (Id pc = 0; pc < module_.functions[fn].code.size(); ++pc)
            validate_instruction(fn, pc);
    }
}

} // namespace egg::bytecode::detail
