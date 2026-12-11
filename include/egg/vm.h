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

// Runs a module and, when trace is not null, writes a step-by-step journal to it.
// The journal goes to a separate stream and does not change program output.
std::optional<Diagnostic> run(const bytecode::Module &module, std::istream &input,
                              std::ostream &output, std::ostream *trace);

} // namespace egg::vm

#endif
