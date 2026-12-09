#include "format.h"
#include "generator.h"

#include <string_view>
#include <type_traits>

namespace egg::bytecode {
namespace {

class Writer {
public:
    std::vector<std::uint8_t> encode(const Module &module);

private:
    void u8(std::uint8_t value) { bytes_.push_back(value); }

    void u32(Id value) {
        for (unsigned shift = 0; shift < 32; shift += 8)
            u8(static_cast<std::uint8_t>(value >> shift));
    }

    void i64(std::int64_t value) {
        const auto bits = static_cast<std::uint64_t>(value);
        for (unsigned shift = 0; shift < 64; shift += 8)
            u8(static_cast<std::uint8_t>(bits >> shift));
    }

    void string(std::string_view value) {
        u32(detail::narrow(value.size()));
        bytes_.insert(bytes_.end(), value.begin(), value.end());
    }

    template <class T, class Emit> void array(const std::vector<T> &values, Emit emit) {
        u32(detail::narrow(values.size()));
        for (const auto &value : values)
            emit(value);
    }

    template <class Emit> void section(Id id, Emit emit) {
        u32(id);
        const auto length_pos = bytes_.size();
        u32(0);
        const auto start = bytes_.size();
        emit();
        const Id length = detail::narrow(bytes_.size() - start);
        for (unsigned index = 0; index < 4; ++index)
            bytes_[length_pos + index] = static_cast<std::uint8_t>(length >> (index * 8));
    }

    void constant(const Constant &value);
    void instruction(const Instruction &value);

    void position(SourcePosition pos) {
        u32(detail::narrow(pos.byte_offset));
        u32(detail::narrow(pos.line));
        u32(detail::narrow(pos.column));
    }

    std::vector<std::uint8_t> bytes_;
};

void Writer::constant(const Constant &value) {
    std::visit(
        [this](const auto &item) {
            using T = std::decay_t<decltype(item)>;
            if constexpr (std::is_same_v<T, std::int64_t>) {
                u8(1);
                i64(item);
            } else if constexpr (std::is_same_v<T, bool>) {
                u8(2);
                u8(item ? 1 : 0);
            } else if constexpr (std::is_same_v<T, CharacterValue>) {
                u8(3);
                u8(item.ascii);
            } else if constexpr (std::is_same_v<T, TextValue>) {
                u8(4);
                string(item.ascii);
            }
        },
        value);
}

void Writer::instruction(const Instruction &value) {
    const auto count = detail::operand_count(value.opcode);
    if (!count)
        throw std::invalid_argument("Unknown bytecode opcode");
    u8(static_cast<std::uint8_t>(value.opcode));
    if (*count >= 1)
        u32(value.operand);
    if (*count == 2)
        u32(value.second_operand);
}

std::vector<std::uint8_t> Writer::encode(const Module &module) {
    bytes_ = {0x42, 0x4F, 0x49, 0x4C};
    u32(1);
    u32(7);
    section(1, [&] { array(module.strings, [this](const auto &entry) { string(entry); }); });
    section(2, [&] {
        array(module.types, [this](Type type) {
            u8(static_cast<std::uint8_t>(type.kind));
            if (type.kind == TypeKind::Vector || type.kind == TypeKind::Class)
                u32(type.reference);
        });
    });
    section(3, [&] {
        array(module.classes, [this](const auto &cls) {
            u32(cls.name);
            u32(cls.constructor);
            array(cls.fields, [this](Field field) {
                u32(field.name);
                u32(field.type);
            });
            array(cls.methods, [this](Id id) { u32(id); });
        });
    });
    section(4, [&] { array(module.constants, [this](const auto &entry) { constant(entry); }); });
    section(5, [&] {
        array(module.functions, [this](const auto &fn) {
            u32(fn.name);
            u8(static_cast<std::uint8_t>(fn.kind));
            u32(fn.owner);
            u32(fn.result);
            u32(fn.parameter_count);
            array(fn.slots, [this](Id id) { u32(id); });
            array(fn.code, [this](const auto &entry) { instruction(entry); });
        });
    });
    section(6, [&] { u32(module.entry); });
    section(7, [&] {
        array(module.functions, [this](const auto &fn) {
            array(fn.code, [this](const auto &entry) {
                u32(entry.source);
                position(entry.range.begin);
                position(entry.range.end);
            });
        });
    });
    return std::move(bytes_);
}

} // namespace

std::vector<std::uint8_t> serialize(const Module &module) { return Writer{}.encode(module); }

} // namespace egg::bytecode
