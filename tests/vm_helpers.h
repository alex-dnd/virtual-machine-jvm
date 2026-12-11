#ifndef EGG_TESTS_VM_HELPERS_H
#define EGG_TESTS_VM_HELPERS_H

// Общие помощники сквозных тестов ВМ: исходник Egg -> compile -> .boiled -> deserialize -> run.

#include "egg/vm.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <sstream>
#include <string>
#include <variant>

namespace egg::vm_test {

inline bytecode::Module source_module(const std::string &source) {
    auto compiled = bytecode::compile(source, "test.egg");
    if (const auto *error = std::get_if<bytecode::CompileDiagnostic>(&compiled))
        FAIL("compile error " << error->range.begin.line << ':' << error->range.begin.column
                              << ": " << error->message);
    return std::get<bytecode::Module>(std::move(compiled));
}

struct Execution {
    std::string output;
    std::optional<vm::Diagnostic> error;
};

// Прогоняет модуль через сериализацию и загрузчик, как это делает `egg run`.
inline Execution execute(const bytecode::Module &module, const std::string &input = {}) {
    const auto bytes = bytecode::serialize(module);
    const auto decoded = bytecode::deserialize(bytes);
    REQUIRE(std::holds_alternative<bytecode::Module>(decoded));
    std::istringstream commands(input);
    std::ostringstream result;
    auto error = vm::run(std::get<bytecode::Module>(decoded), commands, result);
    return {result.str(), std::move(error)};
}

inline Execution run_source(const std::string &source, const std::string &input = {}) {
    return execute(source_module(source), input);
}

// Программа должна завершиться без ошибки и вывести ровно `expected`.
inline void expect_output(const std::string &source, const std::string &expected,
                          const std::string &input = {}) {
    const auto run = run_source(source, input);
    if (run.error)
        FAIL("unexpected VM error at " << run.error->range.begin.line << ':'
                                       << run.error->range.begin.column << ": "
                                       << run.error->message);
    CHECK(run.output == expected);
}

inline const bytecode::Function &function_named(const bytecode::Module &module,
                                                const std::string &name) {
    const auto found =
        std::find_if(module.functions.begin(), module.functions.end(),
                     [&](const auto &function) { return module.strings[function.name] == name; });
    REQUIRE(found != module.functions.end());
    return *found;
}

// Позиция n-й (с нуля) инструкции opcode в функции: ВМ должна сообщить ошибку именно здесь.
inline SourceRange instruction_range(const bytecode::Module &module, const std::string &function,
                                     bytecode::Opcode opcode, std::size_t nth = 0) {
    for (const auto &instruction : function_named(module, function).code)
        if (instruction.opcode == opcode && nth-- == 0)
            return instruction.range;
    FAIL("instruction not found in " << function);
    return {};
}

inline SourceRange builtin_range(const bytecode::Module &module, const std::string &function,
                                 bytecode::Builtin builtin, std::size_t nth = 0) {
    for (const auto &instruction : function_named(module, function).code)
        if (instruction.opcode == bytecode::Opcode::Builtin &&
            instruction.operand == static_cast<bytecode::Id>(builtin) && nth-- == 0)
            return instruction.range;
    FAIL("builtin not found in " << function);
    return {};
}

inline void expect_error_at(const Execution &run, vm::ErrorKind kind, const SourceRange &range) {
    REQUIRE(run.error);
    CHECK(run.error->kind == kind);
    CHECK(run.error->source_name == "test.egg");
    CHECK(run.error->range.begin.line == range.begin.line);
    CHECK(run.error->range.begin.column == range.begin.column);
}

inline void expect_runtime_error_at(const Execution &run, const SourceRange &range) {
    expect_error_at(run, vm::ErrorKind::Runtime, range);
}

} // namespace egg::vm_test

#endif
