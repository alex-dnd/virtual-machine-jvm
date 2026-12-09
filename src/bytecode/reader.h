#ifndef EGG_INTERNAL_BYTECODE_READER_H
#define EGG_INTERNAL_BYTECODE_READER_H

#include "egg/bytecode.h"

#include <array>
#include <utility>

namespace egg::bytecode::detail {

class Reader {
public:
    Reader(const std::vector<std::uint8_t> &bytes, std::size_t begin, std::size_t end)
        : bytes_(bytes), position_(begin), end_(end) {}

    std::size_t position() const { return position_; }
    std::size_t remaining() const { return end_ - position_; }
    std::uint8_t u8();
    Id u32();
    std::int64_t i64();
    Id count(std::size_t minimum_record_size);
    std::string string();
    void skip(std::size_t length);
    void finish() const;

    std::optional<Id> function;
    std::optional<Id> pc;

    [[noreturn]] void fail(std::string message) const {
        throw LoadDiagnostic{position_, std::move(message), function, pc};
    }

private:
    void require(std::size_t length) const;

    const std::vector<std::uint8_t> &bytes_;
    std::size_t position_;
    std::size_t end_;
};

class Decoder {
public:
    explicit Decoder(const std::vector<std::uint8_t> &bytes) : bytes_(bytes) {}
    Module decode();

private:
    enum Section { Strings = 1, Types, Classes, Constants, Functions, Entry, SourceMap };

    void sections();
    Reader reader(Section section) const;
    void read_strings();
    void read_types();
    void read_classes();
    void read_constants();
    void read_functions();
    void read_source_map();

    void validate() const;
    void validate_types() const;
    void validate_classes() const;
    void validate_functions() const;
    void validate_instruction(Id function, Id pc) const;
    bool defaultable(Id type) const;
    [[noreturn]] void invalid(Section section, std::string message) const;

    const std::vector<std::uint8_t> &bytes_;
    std::array<std::pair<std::size_t, std::size_t>, 8> sections_{};
    std::vector<std::vector<std::size_t>> code_offsets_;
    Module module_;
};

} // namespace egg::bytecode::detail

#endif
