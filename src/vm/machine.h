#ifndef EGG_INTERNAL_MACHINE_H
#define EGG_INTERNAL_MACHINE_H

#include "egg/vm.h"

namespace egg::vm::detail {

using bytecode::Id;
using bytecode::Instruction;
using bytecode::Opcode;

using Value = std::variant<std::int64_t, bool>;

struct Place {
    std::size_t frame;
    Id slot;
};

using Operand = std::variant<Value, Place>;

struct Frame {
    Id function;
    Id pc;
    std::vector<std::optional<Value>> slots;
    std::vector<Operand> stack;
};

struct Fault {
    ErrorKind kind;
    std::string message;
};

class Machine {
public:
    Machine(const bytecode::Module &module, std::istream &input, std::ostream &output)
        : module_(module), input_(input), output_(output) {}

    std::optional<Diagnostic> run();

private:
    Frame &frame() { return frames_.back(); }
    const bytecode::Function &function() const {
        return module_.functions[frames_.back().function];
    }

    void step(const Instruction &op);
    void push_frame(Id id, std::vector<Value> parameters);
    void call(Id id);
    void finish(bool with_value);

    Operand pop();
    Value pop_value();
    Place pop_place();
    std::int64_t pop_int();
    bool pop_bool();
    void push(Value value);

    std::optional<Value> &slot(const Place &place);
    Value &read(const Place &place);
    Place local(Id id) const { return {frames_.size() - 1, id}; }
    void store(const Place &place, Value value);
    void end_local(Id id);

    void arithmetic(Opcode opcode);
    void compare(Id comparison, Id type);
    void builtin(bytecode::Builtin builtin);
    std::int64_t read_int();

    [[noreturn]] static void invalid(const char *message);
    [[noreturn]] static void unsupported();
    static Id value_type(const Value &value);

    const bytecode::Module &module_;
    std::istream &input_;
    std::ostream &output_;
    std::vector<Frame> frames_;
};

} // namespace egg::vm::detail

#endif
