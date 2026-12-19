#ifndef EGG_DISASM_H
#define EGG_DISASM_H

#include "egg/bytecode.h"

#include <string>

namespace egg::bytecode {

// Читаемое имя типа: int, vector<char>, имя класса.
std::string type_name(const Module &module, Id type);

// Одна инструкция: мнемоника, операнды и расшифровка в комментарии.
std::string instruction_text(const Module &module, const Function &function, Id index);

// Весь модуль в текстовом формате ассемблера (docs/asm-format.md).
std::string disassemble(const Module &module);

} // namespace egg::bytecode

#endif
