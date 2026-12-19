#ifndef EGG_INTERNAL_BYTECODE_FORMAT_H
#define EGG_INTERNAL_BYTECODE_FORMAT_H

#include "egg/bytecode.h"

#include <optional>

namespace egg::bytecode::detail {

inline std::optional<unsigned> operand_count(Opcode opcode) {
    switch (opcode) {
    case Opcode::MakeVector:
    case Opcode::Compare:
        return 2;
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
        return 1;
    case Opcode::Drop:
    case Opcode::ThisPlace:
    case Opcode::IndexPlace:
    case Opcode::ReadPlace:
    case Opcode::WritePlace:
    case Opcode::IAdd:
    case Opcode::ISub:
    case Opcode::IMul:
    case Opcode::IDiv:
    case Opcode::IRem:
    case Opcode::INeg:
    case Opcode::Not:
    case Opcode::Return:
    case Opcode::ReturnValue:
    case Opcode::CharToInt:
    case Opcode::IntToChar:
        return 0;
    }
    return std::nullopt;
}

} // namespace egg::bytecode::detail

#endif
