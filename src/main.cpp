#include "egg/asm.h"
#include "egg/bytecode.h"
#include "egg/disasm.h"
#include "egg/vm.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace fs = std::filesystem;

namespace {

class TemporaryOutput {
public:
    explicit TemporaryOutput(const fs::path &destination) {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned attempt = 0; attempt < 100; ++attempt) {
            auto candidate = destination.parent_path() / (".egg-output-" + std::to_string(stamp) +
                                                          "-" + std::to_string(attempt));
            if (fs::create_directory(candidate)) {
                directory_ = std::move(candidate);
                return;
            }
        }
        throw std::runtime_error("Cannot create a temporary output directory");
    }

    ~TemporaryOutput() {
        std::error_code ignored;
        fs::remove(directory_ / "program", ignored);
        fs::remove(directory_, ignored);
    }

    TemporaryOutput(const TemporaryOutput &) = delete;
    TemporaryOutput &operator=(const TemporaryOutput &) = delete;

    fs::path file() const { return directory_ / "program"; }

private:
    fs::path directory_;
};

void write_output(const fs::path &destination, const std::vector<std::uint8_t> &bytes) {
    if (bytes.size() > static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max()))
        throw std::length_error("Output is too large");

    TemporaryOutput temporary(destination);
    std::ofstream output(temporary.file(), std::ios::binary);
    output.write(reinterpret_cast<const char *>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    output.close();
    if (!output)
        throw std::runtime_error("Cannot write '" + destination.u8string() + "'");
    fs::rename(temporary.file(), destination);
}

int compile_file(const fs::path &input, const fs::path &output) {
    if (fs::exists(output) && fs::equivalent(input, output))
        throw std::runtime_error("Input and output refer to the same file");

    const auto input_name = input.u8string();
    std::ifstream file(input, std::ios::binary);
    if (!file)
        throw std::runtime_error("Cannot read '" + input_name + "'");
    std::string source{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    auto result = egg::bytecode::compile(std::move(source), input_name);
    if (const auto *error = std::get_if<egg::bytecode::CompileDiagnostic>(&result)) {
        std::cerr << error->source_name << ':' << error->range.begin.line << ':'
                  << error->range.begin.column << ": " << error->message << '\n';
        return 1;
    }

    write_output(output, egg::bytecode::serialize(std::get<egg::bytecode::Module>(result)));
    return 0;
}

int assemble_file(const fs::path &input, const fs::path &output) {
    if (fs::exists(output) && fs::equivalent(input, output))
        throw std::runtime_error("Input and output refer to the same file");

    const auto input_name = input.u8string();
    std::ifstream file(input, std::ios::binary);
    if (!file)
        throw std::runtime_error("Cannot read '" + input_name + "'");
    std::string source{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    auto result = egg::bytecode::assemble(std::move(source), input_name);
    if (const auto *error = std::get_if<egg::bytecode::AsmDiagnostic>(&result)) {
        std::cerr << error->source_name << ':' << error->range.begin.line << ':'
                  << error->range.begin.column << ": " << error->message << '\n';
        return 1;
    }

    write_output(output, egg::bytecode::serialize(std::get<egg::bytecode::Module>(result)));
    return 0;
}

int disassemble_file(const fs::path &input) {
    const auto input_name = input.u8string();
    std::ifstream file(input, std::ios::binary);
    if (!file)
        throw std::runtime_error("Cannot read '" + input_name + "'");
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file),
                                          std::istreambuf_iterator<char>()};
    const auto loaded = egg::bytecode::deserialize(bytes);
    if (const auto *error = std::get_if<egg::bytecode::LoadDiagnostic>(&loaded)) {
        std::cerr << input_name << ": invalid bytecode at byte " << error->byte_offset;
        if (error->function)
            std::cerr << ", function #" << *error->function;
        if (error->pc)
            std::cerr << ", instruction " << *error->pc;
        std::cerr << ": " << error->message << '\n';
        return 1;
    }

    std::cout << egg::bytecode::disassemble(std::get<egg::bytecode::Module>(loaded));
    return 0;
}

int run_file(const fs::path &input, bool trace) {
    const auto input_name = input.u8string();
    std::ifstream file(input, std::ios::binary);
    if (!file)
        throw std::runtime_error("Cannot read '" + input_name + "'");
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file),
                                          std::istreambuf_iterator<char>()};
    const auto loaded = egg::bytecode::deserialize(bytes);
    if (const auto *error = std::get_if<egg::bytecode::LoadDiagnostic>(&loaded)) {
        std::cerr << input_name << ": invalid bytecode at byte " << error->byte_offset;
        if (error->function)
            std::cerr << ", function #" << *error->function;
        if (error->pc)
            std::cerr << ", instruction " << *error->pc;
        std::cerr << ": " << error->message << '\n';
        return 1;
    }

    const auto error = egg::vm::run(std::get<egg::bytecode::Module>(loaded), std::cin, std::cout,
                                    trace ? &std::cerr : nullptr);
    if (!error)
        return 0;
    if (error->kind == egg::vm::ErrorKind::Exit) {
        std::cerr << error->message << '\n';
        return 1;
    }
    std::cerr << error->source_name << ':' << error->range.begin.line << ':'
              << error->range.begin.column << ": ";
    if (error->kind == egg::vm::ErrorKind::InvalidBytecode)
        std::cerr << "invalid bytecode: ";
    else if (error->kind == egg::vm::ErrorKind::Unsupported)
        std::cerr << "unsupported by this VM: ";
    std::cerr << error->message << " (" << error->function << ", pc " << error->pc << ")\n";
    return 1;
}

} // namespace

int main(int argc, char **argv) {
    try {
        const std::string_view command = argc > 1 ? argv[1] : "";
        if (command == "run" &&
            (argc == 3 || (argc == 4 && argv[3] == std::string_view("--trace"))))
            return run_file(fs::u8path(argv[2]), argc == 4);
        if (command == "compile" &&
            (argc == 3 || (argc == 5 && argv[3] == std::string_view("-o")))) {
            const auto input = fs::u8path(argv[2]);
            auto output = input;
            if (argc == 5)
                output = fs::u8path(argv[4]);
            else
                output.replace_extension(".boiled");
            return compile_file(input, output);
        }
        if (command == "asm" &&
            (argc == 3 || (argc == 5 && argv[3] == std::string_view("-o")))) {
            const auto input = fs::u8path(argv[2]);
            auto output = input;
            if (argc == 5)
                output = fs::u8path(argv[4]);
            else
                output.replace_extension(".boiled");
            return assemble_file(input, output);
        }
        if (command == "disasm" && argc == 3)
            return disassemble_file(fs::u8path(argv[2]));
        std::cerr << "Usage: egg compile input.egg [-o output.boiled]\n"
                     "       egg asm input.asm [-o output.boiled]\n"
                     "       egg disasm input.boiled\n"
                     "       egg run input.boiled [--trace]\n";
        return 2;
    } catch (const std::exception &error) {
        std::cerr << "egg: " << error.what() << '\n';
        return 1;
    }
}
