#ifndef EGG_INTERNAL_MACHINE_H
#define EGG_INTERNAL_MACHINE_H

#include "egg/vm.h"
#include "heap.h"

#include <iosfwd>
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
    Id function = 0;
    Id pc = 0;
    std::vector<std::optional<Value>> slots;
    std::vector<Operand> stack;
    std::optional<Place> receiver;
};

// Фазы кадра конструирования (8.3): поля по порядку, тело конструктора, выдача значения.
enum class ConstructionPhase { Fields, Body, Result };

struct ConstructionFrame {
    Id class_id;
    ConstructionPhase phase;
    std::optional<Value> object;
    std::vector<Value> arguments;
    std::size_t next_field;
    Id function;
    Id pc;
};

// Кадр вызова: либо исполняемая функция, либо кадр конструирования объекта.
struct CallFrame {
    enum class Kind { Function, Construction };
    Kind kind;
    Frame frame;
    ConstructionFrame construction;
};

struct Fault {
    ErrorKind kind;
    std::string message;
};

class Machine {
public:
    Machine(const bytecode::Module &module, std::istream &input, std::ostream &output,
            std::ostream *trace = nullptr)
        : module_(module), input_(input), output_(output), trace_(trace) {}

    std::optional<Diagnostic> run();

private:
    Frame &frame() {
        if (frames_.empty() || frames_.back().kind != CallFrame::Kind::Function)
            invalid("No executing frame");
        return frames_.back().frame;
    }
    const bytecode::Function &function() const {
        if (frames_.empty() || frames_.back().kind != CallFrame::Kind::Function)
            invalid("No executing frame");
        return module_.functions[frames_.back().frame.function];
    }

    void step(const Instruction &op);
    void push_frame(Id id, std::vector<Value> parameters);
    void push_method_frame(Id id, Place receiver, std::vector<Value> parameters);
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
    void field_place(Id field);
    void this_place();
    void write_place();
    void end_local(Id id);

    // calls.cpp (8.3): конструкторы и вызовы методов.
    std::optional<Diagnostic> construction_step();
    void construction_fields();
    void start_construction(Id class_id, std::vector<Value> arguments);
    void construct(Id class_id);
    void call_method(Id id);

    // objects.cpp (8.1): значения классов.
    Value make_empty_object(Id class_id);
    Id class_of(const Value &value) const;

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

    // trace.cpp (8.7): журнал исполнения в отдельный поток.
    void trace_instruction(Id function, Id pc);
    void trace_mark(std::string_view action, Id function, std::size_t depth);
    std::string trace_stack() const;

    // arithmetic.cpp (7.1)
    bool equal_values(const Value &left, const Value &right) const;

    [[noreturn]] static void invalid(const char *message);
    [[noreturn]] static void unsupported();

    const bytecode::Module &module_;
    std::istream &input_;
    std::ostream &output_;
    std::ostream *trace_;
    Heap heap_;
    std::vector<CallFrame> frames_;
};

} // namespace egg::vm::detail

#endif
