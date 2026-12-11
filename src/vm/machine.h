#ifndef EGG_INTERNAL_MACHINE_H
#define EGG_INTERNAL_MACHINE_H

#include "egg/vm.h"
#include "heap.h"

#include <string>
#include <string_view>

namespace egg::vm::detail {

using bytecode::Instruction;
using bytecode::Opcode;

// Место хранения: корень (слот активного кадра) и путь из шагов.
// Контракт: docs/vm-values-and-heap.md, раздел «Места хранения».
enum class PlaceRoot { Local, Construction };
struct FieldStep {
    Id field;
};
struct IndexStep {
    std::int64_t index;
};
using PathStep = std::variant<FieldStep, IndexStep>;

struct Place {
    PlaceRoot root;
    std::size_t frame;
    Id slot;
    std::vector<PathStep> path;
    bool whole_this = false;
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

    // places.cpp
    std::optional<Value> &slot(std::size_t frame, Id id);
    const std::optional<Value> &slot(std::size_t frame, Id id) const;
    Place local(Id id) const { return {PlaceRoot::Local, frames_.size() - 1, id, {}, false}; }
    const Value &place_root(const Place &place) const;
    Value &place_root(const Place &place);
    const Value &resolve_read(const Place &place) const;
    Value &resolve_write(const Place &place);
    const Value &index_step(const Value &vector, std::int64_t index) const;
    void store_local(Id id, Value value);
    void index_place();
    void write_place();
    void end_local(Id id);

    void arithmetic(Opcode opcode);
    void compare(Id comparison, Id type);
    void builtin(bytecode::Builtin builtin);
    std::int64_t read_int();

    // vectors.cpp (7.3)
    Value make_vector(Id type, std::vector<Value> elements);
    Value default_value(Id type);
    void vector_builtin(bytecode::Builtin builtin);

    // io.cpp (7.1)
    std::string read_line();
    Value make_text(std::string_view ascii);
    void write_value(const Value &value);
    bool is_text(const Value &value) const;

    // arithmetic.cpp (7.1)
    bool equal_values(const Value &left, const Value &right) const;

    [[noreturn]] static void invalid(const char *message);
    [[noreturn]] static void unsupported();

    const bytecode::Module &module_;
    std::istream &input_;
    std::ostream &output_;
    Heap heap_;
    std::vector<Frame> frames_;
};

} // namespace egg::vm::detail

#endif
