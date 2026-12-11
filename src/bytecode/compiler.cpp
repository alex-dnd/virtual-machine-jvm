#include "generator.h"

#include "egg/parser.h"

namespace egg::bytecode {

CompileResult compile(std::string source, std::string source_name) {
    if (source_name.empty())
        source_name = "<memory>";
    if (source_name.find('\0') != std::string::npos)
        return CompileDiagnostic{"<memory>", {{0, 1, 1}, {0, 1, 1}}, "NUL in source name"};

    auto lexed = Lexer(std::move(source), source_name).tokenize();
    if (lexed.error)
        return CompileDiagnostic{source_name, lexed.error->range, lexed.error->message};

    auto parsed = Parser(std::move(lexed.tokens), source_name).parse();
    if (const auto *error = std::get_if<ParseDiagnostic>(&parsed))
        return CompileDiagnostic{source_name, error->range, error->message};

    const auto &program = std::get<ast::Program>(parsed);
    auto checked = analyze(program);
    if (const auto *error = std::get_if<SemanticDiagnostic>(&checked))
        return CompileDiagnostic{source_name, error->range, error->message};

    return detail::Generator(program, std::get<SemanticInfo>(checked)).run();
}

namespace detail {

Module Generator::run() {
    module_.types = {{TypeKind::Void}, {TypeKind::Int}, {TypeKind::Bool}, {TypeKind::Char}};
    vector_type(3);
    declare_classes();
    declare_functions();
    source_ = string_id(program_.source_name);
    for (function_id_ = 0; function_id_ < bodies_.size(); ++function_id_)
        generate_body(bodies_[function_id_]);
    return std::move(module_);
}

Id Generator::string_id(const std::string &value) {
    const auto [entry, inserted] = strings_.emplace(value, narrow(module_.strings.size()));
    if (inserted)
        module_.strings.push_back(value);
    return entry->second;
}

Id Generator::vector_type(Id element) {
    const auto [entry, inserted] = vector_types_.emplace(element, narrow(module_.types.size()));
    if (inserted)
        module_.types.push_back({TypeKind::Vector, element});
    return entry->second;
}

Id Generator::type_id(const ast::Type &type) {
    if (const auto *primitive = std::get_if<ast::PrimitiveType>(&type.value)) {
        switch (*primitive) {
        case ast::PrimitiveType::Int:
            return 1;
        case ast::PrimitiveType::Bool:
            return 2;
        case ast::PrimitiveType::Char:
            return 3;
        }
    }
    if (const auto *name = std::get_if<ast::Identifier>(&type.value))
        return class_names_.at(name->name);
    return vector_type(type_id(*std::get<ast::VectorType>(type.value).element));
}

Id Generator::type_id(const SemanticType &type) {
    if (const auto *cls = type.class_decl())
        return class_names_.at(cls->name.name);
    if (const auto *element = type.element_type())
        return vector_type(type_id(*element));
    if (type == SemanticType::Int)
        return 1;
    if (type == SemanticType::Bool)
        return 2;
    if (type == SemanticType::Char)
        return 3;
    return 0;
}

Id Generator::type_of(const ast::Expr &expr) {
    const auto conversion = info_.implicit_conversions.find(&expr);
    if (conversion != info_.implicit_conversions.end())
        return type_id(conversion->second);
    return type_id(info_.expression_types.at(&expr));
}

void Generator::declare_classes() {
    for (const auto &decl : program_.declarations) {
        if (const auto *cls = std::get_if<ast::ClassDecl>(&decl)) {
            const Id id = narrow(module_.classes.size());
            classes_.emplace(cls, id);
            class_names_.emplace(cls->name.name, narrow(module_.types.size()));
            module_.types.push_back({TypeKind::Class, id});
            module_.classes.push_back({string_id(cls->name.name), none, {}, {}});
        }
    }
}

void Generator::declare_functions() {
    const auto declare = [this](const ast::FunctionDecl &fn, FunctionKind kind, Id owner) {
        const auto *result = fn.return_type ? std::get_if<ast::Type>(&*fn.return_type) : nullptr;
        const Id id = declare_function(fn.name.name, kind, owner, result ? type_id(*result) : 0,
                                       fn.parameters, fn.body);
        functions_.emplace(&fn, id);
        return id;
    };

    for (const auto &decl : program_.declarations) {
        if (const auto *fn = std::get_if<ast::FunctionDecl>(&decl)) {
            const Id id = declare(*fn, FunctionKind::Global, none);
            if (fn->name.name == "main")
                module_.entry = id;
            continue;
        }

        const auto &cls = std::get<ast::ClassDecl>(decl);
        const Id owner = classes_.at(&cls);
        auto &record = module_.classes.at(owner);
        for (const auto &member : cls.members) {
            if (const auto *field = std::get_if<ast::FieldDecl>(&member)) {
                fields_.emplace(field, narrow(record.fields.size()));
                record.fields.push_back({string_id(field->name.name), type_id(field->type)});
            } else if (const auto *method = std::get_if<ast::FunctionDecl>(&member)) {
                record.methods.push_back(declare(*method, FunctionKind::Method, owner));
            } else {
                const auto &ctor = std::get<ast::ConstructorDecl>(member);
                record.constructor = declare_function("constructor", FunctionKind::Constructor,
                                                      owner, 0, ctor.parameters, ctor.body);
            }
        }
    }
}

Id Generator::declare_function(const std::string &name, FunctionKind kind, Id owner, Id result,
                               const std::vector<ast::Parameter> &parameters,
                               const ast::Block &body) {
    const Id id = narrow(module_.functions.size());
    module_.functions.push_back(
        {string_id(name), kind, owner, result, narrow(parameters.size()), {}, {}});
    bodies_.push_back({parameters, body});
    return id;
}

void Generator::generate_body(const Body &body) {
    slots_.clear();
    for (const auto &parameter : body.parameters)
        declare_slot(parameter.name, type_id(parameter.type));
    if (block(body.block)) {
        // The parsed body ends immediately after its ASCII closing brace.
        auto brace = body.block.range.end;
        --brace.byte_offset;
        --brace.column;
        emit(Opcode::Return, {brace, brace});
    }
}

Id Generator::allocate_slot(Id type) {
    const Id id = narrow(function().slots.size());
    function().slots.push_back(type);
    return id;
}

Id Generator::declare_slot(const ast::Identifier &name, Id type) {
    const Id id = allocate_slot(type);
    slots_.emplace(info_.local_slots.at(&name), id);
    return id;
}

Id Generator::slot(const ast::Identifier &name) const {
    return slots_.at(info_.local_slots.at(&name));
}

Id Generator::constant(Constant value) {
    const Id id = narrow(module_.constants.size());
    module_.constants.push_back(std::move(value));
    return id;
}

Id Generator::emit(Opcode opcode, SourceRange range, Id operand, Id second_operand) {
    const Id index = pc();
    function().code.push_back({opcode, operand, second_operand, source_, range});
    return index;
}

void Generator::patch(Id instruction, Id target) {
    function().code.at(instruction).operand = target;
}

} // namespace detail
} // namespace egg::bytecode
