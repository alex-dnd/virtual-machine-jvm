// Ассемблер: текст формата docs/asm-format.md -> модуль .boiled v1 (задача 8.6).
// Позиции в карте исходника указывают на строки текста ассемблера.

#include "egg/asm.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace egg::bytecode {
namespace {

struct Line {
    std::string text;
    std::size_t offset;
    std::size_t number;
};

struct Token {
    std::string text;
    bool quoted = false;
    std::size_t column = 1;
};

struct ParseError {
    SourceRange range;
    std::string message;
};

bool is_number(const std::string &text) {
    return !text.empty() &&
           std::all_of(text.begin(), text.end(),
                       [](char item) { return item >= '0' && item <= '9'; });
}

std::optional<Opcode> opcode_from_name(std::string_view name) {
    static constexpr std::pair<std::string_view, Opcode> names[] = {
        {"CONST", Opcode::Const},
        {"DEFAULT", Opcode::Default},
        {"LOAD_LOCAL", Opcode::LoadLocal},
        {"STORE_LOCAL", Opcode::StoreLocal},
        {"END_LOCAL", Opcode::EndLocal},
        {"DROP", Opcode::Drop},
        {"LOCAL_PLACE", Opcode::LocalPlace},
        {"THIS_PLACE", Opcode::ThisPlace},
        {"FIELD_PLACE", Opcode::FieldPlace},
        {"INDEX_PLACE", Opcode::IndexPlace},
        {"READ_PLACE", Opcode::ReadPlace},
        {"WRITE_PLACE", Opcode::WritePlace},
        {"MAKE_VECTOR", Opcode::MakeVector},
        {"IADD", Opcode::IAdd},
        {"ISUB", Opcode::ISub},
        {"IMUL", Opcode::IMul},
        {"IDIV", Opcode::IDiv},
        {"IREM", Opcode::IRem},
        {"INEG", Opcode::INeg},
        {"NOT", Opcode::Not},
        {"CMP", Opcode::Compare},
        {"JUMP", Opcode::Jump},
        {"JUMP_IF_TRUE", Opcode::JumpIfTrue},
        {"JUMP_IF_FALSE", Opcode::JumpIfFalse},
        {"CALL", Opcode::Call},
        {"CALL_METHOD", Opcode::CallMethod},
        {"CONSTRUCT", Opcode::Construct},
        {"RETURN", Opcode::Return},
        {"RETURN_VALUE", Opcode::ReturnValue},
        {"BUILTIN", Opcode::Builtin},
        {"EXIT_TEXT", Opcode::ExitText},
        {"CHAR_TO_INT", Opcode::CharToInt},
        {"INT_TO_CHAR", Opcode::IntToChar},
    };
    for (const auto &[text, opcode] : names)
        if (text == name)
            return opcode;
    return std::nullopt;
}

int operand_count(Opcode opcode) {
    switch (opcode) {
    case Opcode::Const:
    case Opcode::Default:
    case Opcode::LoadLocal:
    case Opcode::StoreLocal:
    case Opcode::EndLocal:
    case Opcode::LocalPlace:
    case Opcode::FieldPlace:
    case Opcode::Jump:
    case Opcode::JumpIfTrue:
    case Opcode::JumpIfFalse:
    case Opcode::Call:
    case Opcode::CallMethod:
    case Opcode::Construct:
    case Opcode::Builtin:
    case Opcode::ExitText:
        return 1;
    case Opcode::MakeVector:
    case Opcode::Compare:
        return 2;
    default:
        return 0;
    }
}

bool is_jump(Opcode opcode) {
    return opcode == Opcode::Jump || opcode == Opcode::JumpIfTrue ||
           opcode == Opcode::JumpIfFalse;
}

class Assembler {
public:
    Assembler(std::string text, std::string source_name)
        : text_(std::move(text)), source_name_(std::move(source_name)) {}

    AsmResult run() {
        try {
            split_lines();
            for (const auto &line : lines_)
                parse_line(line);
            resolve_jumps();
            return finish();
        } catch (const ParseError &error) {
            return AsmDiagnostic{source_name_, error.range, error.message};
        }
    }

private:
    [[noreturn]] void fail(const SourceRange &range, std::string message) const {
        throw ParseError{range, std::move(message)};
    }

    SourceRange line_range(const Line &line) const {
        return {{line.offset, line.number, 1},
                {line.offset + line.text.size(), line.number, line.text.size() + 1}};
    }

    SourceRange token_range(const Line &line, const Token &token) const {
        return {{line.offset + token.column - 1, line.number, token.column},
                {line.offset + token.column - 1 + token.text.size(), line.number,
                 token.column + token.text.size()}};
    }

    SourceRange point(std::size_t column) const {
        return {{0, 1, column}, {0, 1, column + 1}};
    }

    void split_lines() {
        std::size_t start = 0;
        std::size_t number = 1;
        while (start < text_.size()) {
            const auto end = text_.find('\n', start);
            const auto stop = end == std::string::npos ? text_.size() : end;
            lines_.push_back({text_.substr(start, stop - start), start, number});
            ++number;
            if (end == std::string::npos)
                break;
            start = end + 1;
        }
    }

    std::vector<Token> tokenize(const Line &line) const {
        std::vector<Token> tokens;
        std::size_t index = 0;
        while (index < line.text.size()) {
            const char item = line.text[index];
            if (item == ' ' || item == '\t' || item == '\r') {
                ++index;
                continue;
            }
            if (item == ';')
                break;
            if (item != '"') {
                const auto start = index;
                while (index < line.text.size() && line.text[index] != ' ' &&
                       line.text[index] != '\t' && line.text[index] != '\r' &&
                       line.text[index] != ';')
                    ++index;
                tokens.push_back({line.text.substr(start, index - start), false, start + 1});
                continue;
            }

            const auto column = index + 1;
            ++index;
            std::string value;
            bool closed = false;
            while (index < line.text.size()) {
                char item = line.text[index];
                if (item == '"') {
                    ++index;
                    closed = true;
                    break;
                }
                if (item != '\\') {
                    value += item;
                    ++index;
                    continue;
                }
                if (index + 1 >= line.text.size())
                    fail(point(column), "Unterminated escape sequence");
                const char escape = line.text[index + 1];
                index += 2;
                switch (escape) {
                case 'n':
                    value += '\n';
                    break;
                case 'r':
                    value += '\r';
                    break;
                case 't':
                    value += '\t';
                    break;
                case '\\':
                    value += '\\';
                    break;
                case '"':
                    value += '"';
                    break;
                case '0':
                    value += '\0';
                    break;
                case 'x': {
                    if (index + 1 >= line.text.size())
                        fail(point(column), "Incomplete \\x escape");
                    const auto digit = [](char symbol) -> int {
                        if (symbol >= '0' && symbol <= '9')
                            return symbol - '0';
                        if (symbol >= 'A' && symbol <= 'F')
                            return symbol - 'A' + 10;
                        if (symbol >= 'a' && symbol <= 'f')
                            return symbol - 'a' + 10;
                        return -1;
                    };
                    const int high = digit(line.text[index]);
                    const int low = digit(line.text[index + 1]);
                    if (high < 0 || low < 0)
                        fail(point(column), "Invalid \\x escape");
                    value += static_cast<char>((high << 4) | low);
                    index += 2;
                    break;
                }
                default:
                    fail(point(column), "Unknown escape sequence");
                }
            }
            if (!closed)
                fail(point(column), "Unterminated string");
            tokens.push_back({std::move(value), true, column});
        }
        return tokens;
    }

    Id intern(std::string_view value) {
        for (Id id = 0; id < module_.strings.size(); ++id)
            if (module_.strings[id] == value)
                return id;
        module_.strings.emplace_back(value);
        return static_cast<Id>(module_.strings.size() - 1);
    }

    Id parse_id(const Token &token, const Line &line, std::string_view what) const {
        std::uint64_t value = 0;
        const auto *begin = token.text.data();
        const auto *end = begin + token.text.size();
        const auto result = std::from_chars(begin, end, value);
        if (token.quoted || token.text.empty() || result.ec != std::errc{} ||
            result.ptr != end || value > std::numeric_limits<Id>::max())
            fail(token_range(line, token), "Expected " + std::string(what));
        return static_cast<Id>(value);
    }

    std::int64_t parse_int(const Token &token, const Line &line) const {
        std::int64_t value = 0;
        const auto *begin = token.text.data();
        const auto *end = begin + token.text.size();
        const auto result = std::from_chars(begin, end, value);
        if (token.quoted || token.text.empty() || result.ec != std::errc{} ||
            result.ptr != end)
            fail(token_range(line, token), "Expected an integer");
        return value;
    }

    Id name_id(const Token &token, const Line &line) {
        if (token.text.empty())
            fail(token_range(line, token), "Name cannot be empty");
        if (token.text.find('\0') != std::string::npos)
            fail(token_range(line, token), "NUL is not allowed in names");
        return intern(token.text);
    }

    Id builtin_id(const Token &token, const Line &line) const {
        static constexpr std::pair<std::string_view, Builtin> names[] = {
            {"PRINT", Builtin::Print},         {"PRINTLN", Builtin::Println},
            {"READ_INT", Builtin::ReadInt},    {"READ_LINE", Builtin::ReadLine},
            {"VEC_SIZE", Builtin::VectorSize}, {"VEC_EMPTY", Builtin::VectorEmpty},
            {"VEC_PUSH", Builtin::VectorPush}, {"VEC_POP", Builtin::VectorPop},
            {"VEC_REMOVE", Builtin::VectorRemove},
            {"VEC_CLEAR", Builtin::VectorClear},
        };
        for (const auto &[name, builtin] : names)
            if (name == token.text)
                return static_cast<Id>(builtin);
        fail(token_range(line, token), "Unknown builtin '" + token.text + "'");
    }

    Id comparison_id(const Token &token, const Line &line) const {
        static constexpr std::pair<std::string_view, Comparison> names[] = {
            {"EQ", Comparison::Equal},        {"NE", Comparison::NotEqual},
            {"LT", Comparison::Less},         {"LE", Comparison::LessEqual},
            {"GT", Comparison::Greater},      {"GE", Comparison::GreaterEqual},
        };
        for (const auto &[name, comparison] : names)
            if (name == token.text)
                return static_cast<Id>(comparison);
        fail(token_range(line, token), "Unknown comparison '" + token.text + "'");
    }

    void expect(const std::vector<Token> &tokens, std::size_t count, const Line &line) const {
        if (tokens.size() != count)
            fail(line_range(line), "Expected " + std::to_string(count) + " fields");
    }

    void parse_line(const Line &line) {
        const auto tokens = tokenize(line);
        if (tokens.empty())
            return;

        if (tokens.size() == 1 && !tokens[0].quoted && tokens[0].text.size() > 1 &&
            tokens[0].text.back() == ':') {
            if (!current_function_)
                fail(token_range(line, tokens[0]), "Label outside a function");
            const auto name = tokens[0].text.substr(0, tokens[0].text.size() - 1);
            auto &labels = labels_[*current_function_];
            for (const auto &[existing, position] : labels) {
                (void)position;
                if (existing == name)
                    fail(token_range(line, tokens[0]), "Duplicate label '" + name + "'");
            }
            labels.emplace_back(name,
                                static_cast<Id>(module_.functions[*current_function_].code.size()));
            return;
        }

        if (!tokens[0].quoted && is_number(tokens[0].text)) {
            parse_instruction(line, tokens);
            return;
        }

        const std::string &directive = tokens[0].text;
        if (directive == "type")
            parse_type(line, tokens);
        else if (directive == "class")
            parse_class(line, tokens);
        else if (directive == "field")
            parse_field(line, tokens);
        else if (directive == "method")
            parse_method(line, tokens);
        else if (directive == "constant")
            parse_constant(line, tokens);
        else if (directive == "function")
            parse_function(line, tokens);
        else if (directive == "slot")
            parse_slot(line, tokens);
        else if (directive == "entry")
            parse_entry(line, tokens);
        else
            fail(token_range(line, tokens[0]), "Unknown directive '" + directive + "'");
    }

    void parse_type(const Line &line, const std::vector<Token> &tokens) {
        if (tokens.size() < 3)
            fail(line_range(line), "Expected a type declaration");
        const Id id = parse_id(tokens[1], line, "type id");
        if (id != module_.types.size())
            fail(token_range(line, tokens[1]), "Type ids must be sequential");
        const std::string &kind = tokens[2].text;
        if (kind == "void" || kind == "int" || kind == "bool" || kind == "char") {
            expect(tokens, 3, line);
            const TypeKind value = kind == "void"   ? TypeKind::Void
                                   : kind == "int"  ? TypeKind::Int
                                   : kind == "bool" ? TypeKind::Bool
                                                    : TypeKind::Char;
            module_.types.push_back({value, 0});
            return;
        }
        if (kind != "vector" && kind != "class")
            fail(token_range(line, tokens[2]), "Unknown type kind '" + kind + "'");
        expect(tokens, 4, line);
        const Id reference = parse_id(tokens[3], line, "type reference");
        module_.types.push_back({kind == "vector" ? TypeKind::Vector : TypeKind::Class, reference});
    }

    void parse_class(const Line &line, const std::vector<Token> &tokens) {
        expect(tokens, 5, line);
        const Id id = parse_id(tokens[1], line, "class id");
        if (id != module_.classes.size())
            fail(token_range(line, tokens[1]), "Class ids must be sequential");
        Class cls{name_id(tokens[2], line), none, {}, {}};
        if (tokens[4].text == "none")
            cls.constructor = none;
        else
            cls.constructor = parse_id(tokens[4], line, "constructor id or 'none'");
        module_.classes.push_back(std::move(cls));
        current_class_ = id;
        current_function_.reset();
    }

    void parse_field(const Line &line, const std::vector<Token> &tokens) {
        expect(tokens, 4, line);
        if (!current_class_)
            fail(token_range(line, tokens[0]), "Field outside a class");
        auto &cls = module_.classes[*current_class_];
        const Id index = parse_id(tokens[1], line, "field index");
        if (index != cls.fields.size())
            fail(token_range(line, tokens[1]), "Field indices must be sequential");
        cls.fields.push_back({name_id(tokens[2], line), parse_id(tokens[3], line, "field type")});
    }

    void parse_method(const Line &line, const std::vector<Token> &tokens) {
        expect(tokens, 2, line);
        if (!current_class_)
            fail(token_range(line, tokens[0]), "Method outside a class");
        module_.classes[*current_class_].methods.push_back(
            parse_id(tokens[1], line, "function id"));
    }

    void parse_constant(const Line &line, const std::vector<Token> &tokens) {
        if (tokens.size() < 4)
            fail(line_range(line), "Expected a constant declaration");
        const Id id = parse_id(tokens[1], line, "constant id");
        if (id != module_.constants.size())
            fail(token_range(line, tokens[1]), "Constant ids must be sequential");
        const std::string &kind = tokens[2].text;
        if (kind == "int") {
            expect(tokens, 4, line);
            module_.constants.emplace_back(parse_int(tokens[3], line));
        } else if (kind == "bool") {
            expect(tokens, 4, line);
            if (tokens[3].text == "true")
                module_.constants.emplace_back(true);
            else if (tokens[3].text == "false")
                module_.constants.emplace_back(false);
            else
                fail(token_range(line, tokens[3]), "Expected 'true' or 'false'");
        } else if (kind == "char") {
            expect(tokens, 4, line);
            const auto value = parse_int(tokens[3], line);
            if (value < 0 || value > 127)
                fail(token_range(line, tokens[3]), "Char constant must be in 0..127");
            module_.constants.emplace_back(CharacterValue{static_cast<std::uint8_t>(value)});
        } else if (kind == "text") {
            expect(tokens, 4, line);
            if (!tokens[3].quoted)
                fail(token_range(line, tokens[3]), "Text constant requires a quoted string");
            for (const char item : tokens[3].text)
                if (static_cast<unsigned char>(item) > 127)
                    fail(token_range(line, tokens[3]), "Text constant must be ASCII");
            module_.constants.emplace_back(TextValue{tokens[3].text});
        } else {
            fail(token_range(line, tokens[2]), "Unknown constant kind '" + kind + "'");
        }
    }

    void parse_function(const Line &line, const std::vector<Token> &tokens) {
        expect(tokens, 7, line);
        const Id id = parse_id(tokens[1], line, "function id");
        if (id != module_.functions.size())
            fail(token_range(line, tokens[1]), "Function ids must be sequential");
        Function function{name_id(tokens[2], line), FunctionKind::Global, none, 0, 0, {}, {}};
        const std::string &kind = tokens[3].text;
        if (kind == "global")
            function.kind = FunctionKind::Global;
        else if (kind == "method")
            function.kind = FunctionKind::Method;
        else if (kind == "constructor")
            function.kind = FunctionKind::Constructor;
        else
            fail(token_range(line, tokens[3]), "Unknown function kind '" + kind + "'");
        if (tokens[4].text != "none") {
            if (function.kind == FunctionKind::Global)
                fail(token_range(line, tokens[4]), "Global function has no owner");
            function.owner = parse_id(tokens[4], line, "owner class id or 'none'");
        } else if (function.kind != FunctionKind::Global) {
            fail(token_range(line, tokens[4]), "Method requires an owner class");
        }
        function.result = parse_id(tokens[5], line, "result type id");
        function.parameter_count = parse_id(tokens[6], line, "parameter count");
        module_.functions.push_back(std::move(function));
        labels_.resize(module_.functions.size());
        current_function_ = id;
        current_class_.reset();
    }

    void parse_slot(const Line &line, const std::vector<Token> &tokens) {
        expect(tokens, 2, line);
        if (!current_function_)
            fail(token_range(line, tokens[0]), "Slot outside a function");
        module_.functions[*current_function_].slots.push_back(
            parse_id(tokens[1], line, "slot type id"));
    }

    void parse_entry(const Line &line, const std::vector<Token> &tokens) {
        expect(tokens, 2, line);
        if (entry_seen_)
            fail(token_range(line, tokens[0]), "Duplicate entry directive");
        module_.entry = parse_id(tokens[1], line, "entry function id");
        entry_seen_ = true;
    }

    void parse_instruction(const Line &line, const std::vector<Token> &tokens) {
        if (!current_function_)
            fail(token_range(line, tokens[0]), "Instruction outside a function");
        auto &function = module_.functions[*current_function_];
        const Id pc = parse_id(tokens[0], line, "instruction index");
        if (pc != function.code.size())
            fail(token_range(line, tokens[0]),
                 "Instruction index " + std::to_string(pc) + " does not match position " +
                     std::to_string(function.code.size()));
        if (tokens.size() < 2)
            fail(line_range(line), "Expected a mnemonic");
        const auto opcode = opcode_from_name(tokens[1].text);
        if (!opcode)
            fail(token_range(line, tokens[1]), "Unknown mnemonic '" + tokens[1].text + "'");
        const int count = operand_count(*opcode);
        if (tokens.size() != static_cast<std::size_t>(2 + count))
            fail(line_range(line), "Instruction '" + tokens[1].text + "' expects " +
                                       std::to_string(count) + " operand(s)");

        Instruction instruction{*opcode, 0, 0, intern(source_name_), line_range(line)};
        if (count == 1) {
            if (is_jump(*opcode) && !is_number(tokens[2].text)) {
                pending_.push_back({*current_function_, pc, tokens[2].text,
                                    token_range(line, tokens[2])});
            } else if (*opcode == Opcode::Builtin) {
                instruction.operand = builtin_id(tokens[2], line);
            } else {
                instruction.operand = parse_id(tokens[2], line, "operand");
            }
        } else if (count == 2) {
            if (*opcode == Opcode::Compare) {
                instruction.operand = comparison_id(tokens[2], line);
                instruction.second_operand = parse_id(tokens[3], line, "type id");
            } else {
                instruction.operand = parse_id(tokens[2], line, "type id");
                instruction.second_operand = parse_id(tokens[3], line, "element count");
            }
        }
        function.code.push_back(instruction);
    }

    void resolve_jumps() {
        for (const auto &jump : pending_) {
            Id target = none;
            for (const auto &[name, pc] : labels_[jump.function]) {
                if (name == jump.label) {
                    target = pc;
                    break;
                }
            }
            if (target == none)
                fail(jump.range, "Unknown label '" + jump.label + "'");
            module_.functions[jump.function].code[jump.instruction].operand = target;
        }
    }

    AsmResult finish() {
        try {
            const auto bytes = serialize(module_);
            const auto loaded = deserialize(bytes);
            if (const auto *error = std::get_if<LoadDiagnostic>(&loaded)) {
                auto range = point(1);
                if (error->function && *error->function < module_.functions.size()) {
                    const auto &code = module_.functions[*error->function].code;
                    if (error->pc && *error->pc < code.size())
                        range = code[*error->pc].range;
                }
                fail(range, "Invalid module: " + error->message + " (byte " +
                                std::to_string(error->byte_offset) + ")");
            }
            return std::get<Module>(loaded);
        } catch (const std::length_error &error) {
            fail(point(1), error.what());
        }
    }

    std::string text_;
    std::string source_name_;
    std::vector<Line> lines_;
    Module module_;
    bool entry_seen_ = false;
    std::optional<Id> current_class_;
    std::optional<Id> current_function_;
    std::vector<std::vector<std::pair<std::string, Id>>> labels_;

    struct PendingJump {
        Id function;
        Id instruction;
        std::string label;
        SourceRange range;
    };
    std::vector<PendingJump> pending_;
};

} // namespace

AsmResult assemble(std::string text, std::string source_name) {
    if (source_name.empty())
        source_name = "<asm>";
    return Assembler(std::move(text), std::move(source_name)).run();
}

} // namespace egg::bytecode
