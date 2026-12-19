#include "reader.h"

#include "format.h"

#include <limits>
#include <tuple>
#include <unordered_set>

namespace egg::bytecode::detail {
namespace {

bool valid_name_bytes(const std::string &text) {
    for (std::size_t i = 0; i < text.size();) {
        const auto head = static_cast<unsigned char>(text[i++]);
        if (head == 0)
            return false;
        if (head < 0x80)
            continue;

        unsigned tail;
        unsigned minimum;
        unsigned codepoint;
        if (head >= 0xC2 && head <= 0xDF) {
            tail = 1;
            minimum = 0x80;
            codepoint = head & 0x1F;
        } else if (head >= 0xE0 && head <= 0xEF) {
            tail = 2;
            minimum = 0x800;
            codepoint = head & 0x0F;
        } else if (head >= 0xF0 && head <= 0xF4) {
            tail = 3;
            minimum = 0x10000;
            codepoint = head & 0x07;
        } else {
            return false;
        }

        if (tail > text.size() - i)
            return false;
        for (unsigned n = 0; n < tail; ++n) {
            const auto next = static_cast<unsigned char>(text[i++]);
            if ((next & 0xC0) != 0x80)
                return false;
            codepoint = (codepoint << 6) | (next & 0x3F);
        }
        if (codepoint < minimum || codepoint > 0x10FFFF ||
            (codepoint >= 0xD800 && codepoint <= 0xDFFF))
            return false;
    }
    return true;
}

} // namespace

void Reader::require(std::size_t length) const {
    if (length > remaining())
        fail("Truncated bytecode record");
}

std::uint8_t Reader::u8() {
    require(1);
    return bytes_[position_++];
}

Id Reader::u32() {
    require(4);
    Id result = 0;
    for (unsigned shift = 0; shift < 32; shift += 8)
        result |= static_cast<Id>(bytes_[position_++]) << shift;
    return result;
}

std::int64_t Reader::i64() {
    require(8);
    std::uint64_t bits = 0;
    for (unsigned shift = 0; shift < 64; shift += 8)
        bits |= static_cast<std::uint64_t>(bytes_[position_++]) << shift;
    if (bits <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
        return static_cast<std::int64_t>(bits);
    return -1 - static_cast<std::int64_t>(~bits);
}

Id Reader::count(std::size_t minimum_record_size) {
    const Id size = u32();
    if (size > remaining() / minimum_record_size)
        fail("Record count exceeds the remaining section size");
    return size;
}

std::string Reader::string() {
    const Id length = u32();
    require(length);
    const auto *start = reinterpret_cast<const char *>(bytes_.data() + position_);
    position_ += length;
    return std::string(start, length);
}

void Reader::skip(std::size_t length) {
    require(length);
    position_ += length;
}

void Reader::finish() const {
    if (remaining() != 0)
        fail("Unexpected bytes after the last record");
}

void Decoder::sections() {
    Reader input(bytes_, 0, bytes_.size());
    if (input.u32() != 0x4C494F42u)
        throw LoadDiagnostic{0, "Expected BOIL signature", {}, {}};
    if (input.u32() != 1)
        throw LoadDiagnostic{4, "Unsupported .boiled version", {}, {}};

    const auto count = input.count(8);
    std::unordered_set<Id> seen;
    for (Id index = 0; index < count; ++index) {
        const auto id = input.u32();
        const auto length = input.u32();
        const auto begin = input.position();
        input.skip(length);
        if (!seen.insert(id).second)
            input.fail("Duplicate section identifier");
        if (id >= Strings && id <= SourceMap)
            sections_[id] = {begin, input.position()};
        else if ((id & 0x80000000u) == 0)
            input.fail("Unknown required section");
    }
    input.finish();
    for (Id id = Strings; id <= SourceMap; ++id) {
        if (!seen.count(id))
            input.fail("Missing required section " + std::to_string(id));
    }
}

Reader Decoder::reader(Section section) const {
    const auto [begin, end] = sections_[section];
    return Reader(bytes_, begin, end);
}

void Decoder::read_strings() {
    auto input = reader(Strings);
    const auto count = input.count(4);
    for (Id id = 0; id < count; ++id) {
        auto text = input.string();
        if (!valid_name_bytes(text))
            input.fail("Invalid UTF-8 string or NUL in name");
        module_.strings.push_back(std::move(text));
    }
    input.finish();
}

void Decoder::read_types() {
    auto input = reader(Types);
    const auto count = input.count(1);
    for (Id id = 0; id < count; ++id) {
        const auto kind = static_cast<TypeKind>(input.u8());
        if (kind > TypeKind::Class)
            input.fail("Unknown type kind");
        const bool referenced = kind == TypeKind::Class || kind == TypeKind::Vector;
        module_.types.push_back({kind, referenced ? input.u32() : 0});
    }
    input.finish();
}

void Decoder::read_classes() {
    auto input = reader(Classes);
    const auto count = input.count(16);
    for (Id id = 0; id < count; ++id) {
        Class cls{input.u32(), input.u32(), {}, {}};
        const auto fields = input.count(8);
        for (Id field = 0; field < fields; ++field)
            cls.fields.push_back({input.u32(), input.u32()});
        const auto methods = input.count(4);
        for (Id method = 0; method < methods; ++method)
            cls.methods.push_back(input.u32());
        module_.classes.push_back(std::move(cls));
    }
    input.finish();
}

void Decoder::read_constants() {
    auto input = reader(Constants);
    const auto count = input.count(2);
    for (Id id = 0; id < count; ++id) {
        switch (input.u8()) {
        case 1:
            module_.constants.emplace_back(input.i64());
            break;
        case 2: {
            const auto value = input.u8();
            if (value > 1)
                input.fail("Invalid bool constant");
            module_.constants.emplace_back(value != 0);
            break;
        }
        case 3: {
            const auto value = input.u8();
            if (value > 127)
                input.fail("Invalid char constant");
            module_.constants.emplace_back(CharacterValue{value});
            break;
        }
        case 4: {
            auto value = input.string();
            for (const unsigned char byte : value) {
                if (byte > 127)
                    input.fail("Invalid ASCII text constant");
            }
            module_.constants.emplace_back(TextValue{std::move(value)});
            break;
        }
        default:
            input.fail("Unknown constant kind");
        }
    }
    input.finish();
}

void Decoder::read_functions() {
    auto input = reader(Functions);
    const auto count = input.count(25);
    for (Id id = 0; id < count; ++id) {
        input.function = id;
        input.pc.reset();
        const auto name = input.u32();
        const auto kind = static_cast<FunctionKind>(input.u8());
        if (kind > FunctionKind::Constructor)
            input.fail("Unknown function kind");
        Function function{name, kind, input.u32(), input.u32(), input.u32(), {}, {}};
        const auto slots = input.count(4);
        for (Id slot = 0; slot < slots; ++slot)
            function.slots.push_back(input.u32());
        const auto instructions = input.count(1);
        if (instructions == 0)
            input.fail("Function has no instructions");
        code_offsets_.emplace_back();
        for (Id pc = 0; pc < instructions; ++pc) {
            input.pc = pc;
            code_offsets_.back().push_back(input.position());
            Instruction instruction{static_cast<Opcode>(input.u8()), 0, 0, 0, {}};
            const auto operands = operand_count(instruction.opcode);
            if (!operands)
                input.fail("Unknown opcode");
            if (*operands >= 1)
                instruction.operand = input.u32();
            if (*operands == 2)
                instruction.second_operand = input.u32();
            function.code.push_back(instruction);
        }
        module_.functions.push_back(std::move(function));
    }
    input.finish();
}

void Decoder::read_source_map() {
    auto input = reader(SourceMap);
    if (input.count(4) != module_.functions.size())
        input.fail("Source map function count does not match FUNCTIONS");

    const auto position = [&input]() -> SourcePosition {
        return {input.u32(), input.u32(), input.u32()};
    };
    for (Id fn = 0; fn < module_.functions.size(); ++fn) {
        input.function = fn;
        input.pc.reset();
        auto &code = module_.functions[fn].code;
        if (input.count(28) != code.size())
            input.fail("Source map instruction count does not match FUNCTIONS");
        for (Id pc = 0; pc < code.size(); ++pc) {
            input.pc = pc;
            auto &instruction = code[pc];
            instruction.source = input.u32();
            instruction.range = {position(), position()};
            if (instruction.source >= module_.strings.size() ||
                module_.strings[instruction.source].empty())
                input.fail("Invalid source file name reference");
            const auto &begin = instruction.range.begin;
            const auto &end = instruction.range.end;
            if (!begin.line || !end.line || !begin.column || !end.column ||
                begin.byte_offset > end.byte_offset ||
                std::tie(begin.line, begin.column) > std::tie(end.line, end.column))
                input.fail("Invalid source range");
        }
    }
    input.finish();
}

Module Decoder::decode() {
    sections();
    read_strings();
    read_types();
    read_classes();
    read_constants();
    read_functions();
    auto input = reader(Entry);
    module_.entry = input.u32();
    input.finish();
    read_source_map();
    validate();
    return std::move(module_);
}

} // namespace egg::bytecode::detail

namespace egg::bytecode {

LoadResult deserialize(const std::vector<std::uint8_t> &bytes) {
    try {
        return detail::Decoder(bytes).decode();
    } catch (LoadDiagnostic &error) {
        return std::move(error);
    }
}

} // namespace egg::bytecode
