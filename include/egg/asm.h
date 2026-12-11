#ifndef EGG_ASM_H
#define EGG_ASM_H

#include "egg/bytecode.h"

#include <string>
#include <variant>

namespace egg::bytecode {

struct AsmDiagnostic {
    std::string source_name;
    SourceRange range;
    std::string message;
};

using AsmResult = std::variant<Module, AsmDiagnostic>;

// Переводит текст в формате docs/asm-format.md в модуль .boiled v1.
AsmResult assemble(std::string text, std::string source_name);

} // namespace egg::bytecode

#endif
