#pragma once

#include "parser_helpers.h"

#include "egg/semantic.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <variant>

namespace test {

// Хранит дерево вместе с результатом: SemanticInfo ссылается на его узлы.
struct Analyzed {
    egg::ParseResult parsed;
    egg::SemanticResult result;

    const egg::ast::Program &program() const { return std::get<egg::ast::Program>(parsed); }
    bool ok() const { return std::holds_alternative<egg::SemanticInfo>(result); }
    const egg::SemanticInfo &info() const { return std::get<egg::SemanticInfo>(result); }
    const egg::SemanticDiagnostic &error() const {
        return std::get<egg::SemanticDiagnostic>(result);
    }
};

// Исходник → Lexer → Parser → egg::analyze. Синтаксическая ошибка валит тест.
inline Analyzed analyze(const std::string &source,
                        const std::string &source_name = "<test>") {
    Analyzed out{parse(source, source_name), egg::SemanticInfo{}};
    REQUIRE(std::holds_alternative<egg::ast::Program>(out.parsed));
    out.result = egg::analyze(out.program());
    return out;
}

} // namespace test
