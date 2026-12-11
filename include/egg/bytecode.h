#ifndef EGG_BYTECODE_H
#define EGG_BYTECODE_H

#include "egg/lexer.h"

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace egg::bytecode {

using Id = std::uint32_t;
inline constexpr Id none = 0xFFFFFFFFu;

enum class TypeKind : std::uint8_t { Void = 0, Int, Bool, Char, Vector, Class };
enum class FunctionKind : std::uint8_t { Global = 0, Method, Constructor };

enum class Opcode : std::uint8_t {
    Const = 0x01,
    Default = 0x02,
    LoadLocal = 0x03,
    StoreLocal = 0x04,
    EndLocal = 0x05,
    Drop = 0x06,
    LocalPlace = 0x07,
    ThisPlace = 0x08,
    FieldPlace = 0x09,
    IndexPlace = 0x0A,
    ReadPlace = 0x0B,
    WritePlace = 0x0C,
    MakeVector = 0x0D,
    IAdd = 0x0E,
    ISub = 0x0F,
    IMul = 0x10,
    IDiv = 0x11,
    IRem = 0x12,
    INeg = 0x13,
    Not = 0x14,
    Compare = 0x15,
    Jump = 0x16,
    JumpIfTrue = 0x17,
    JumpIfFalse = 0x18,
    Call = 0x19,
    CallMethod = 0x1A,
    Construct = 0x1B,
    Return = 0x1C,
    ReturnValue = 0x1D,
    Builtin = 0x1E,
    ExitText = 0x1F,
    CharToInt = 0x20,
    IntToChar = 0x21
};

enum class Comparison : Id { Equal = 0, NotEqual, Less, LessEqual, Greater, GreaterEqual };
enum class Builtin : Id {
    Print = 0,
    Println,
    ReadInt,
    ReadLine,
    VectorSize,
    VectorEmpty,
    VectorPush,
    VectorPop,
    VectorRemove,
    VectorClear
};

struct Instruction {
    Opcode opcode;
    Id operand = 0;
    Id second_operand = 0;
    Id source;
    SourceRange range;
};

struct Type {
    TypeKind kind;
    Id reference = 0; // Element type for Vector, class ID for Class.
};

struct Field {
    Id name;
    Id type;
};

struct Class {
    Id name;
    Id constructor = none;
    std::vector<Field> fields;
    std::vector<Id> methods;
};

using Constant = std::variant<std::int64_t, bool, CharacterValue, TextValue>;

struct Function {
    Id name;
    FunctionKind kind;
    Id owner;
    Id result;
    Id parameter_count;
    std::vector<Id> slots;
    std::vector<Instruction> code;
};

struct Module {
    std::vector<std::string> strings;
    std::vector<Type> types;
    std::vector<Class> classes;
    std::vector<Constant> constants;
    std::vector<Function> functions;
    Id entry = none;
};

struct CompileDiagnostic {
    std::string source_name;
    SourceRange range;
    std::string message;
};

using CompileResult = std::variant<Module, CompileDiagnostic>;

// Runs the frontend and generates a module that owns all data needed for serialization.
CompileResult compile(std::string source, std::string source_name = "<memory>");

// Encodes a valid module as .boiled v1. Throws length_error if a field exceeds the format limit.
std::vector<std::uint8_t> serialize(const Module &module);

struct LoadDiagnostic {
    std::size_t byte_offset;
    std::string message;
    std::optional<Id> function;
    std::optional<Id> pc;
};

using LoadResult = std::variant<Module, LoadDiagnostic>;

// Decodes and validates the structure of a .boiled v1 image.
LoadResult deserialize(const std::vector<std::uint8_t> &bytes);

} // namespace egg::bytecode

#endif
