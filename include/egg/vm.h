#ifndef EGG_VM_H
#define EGG_VM_H

#include "egg/bytecode.h"

#include <iosfwd>
#include <optional>

namespace egg::vm {

enum class ErrorKind { InvalidBytecode, Runtime, Unsupported, Exit };

struct Diagnostic {
    ErrorKind kind;
    std::string message;
    std::string source_name;
    SourceRange range;
    std::string function;
    bytecode::Id pc;
};

// Runs a module produced by compile() or validated by deserialize().
// An empty result means that main returned successfully.
std::optional<Diagnostic> run(const bytecode::Module &module, std::istream &input,
                              std::ostream &output);

} // namespace egg::vm

#endif
