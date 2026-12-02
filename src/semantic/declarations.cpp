#include "analyzer.h"

#include <stdexcept>
#include <utility>

namespace egg {

SemanticResult analyze(const ast::Program &program) {
    return detail::Analyzer(program).run();
}

} // namespace egg

namespace egg::detail {

SemanticResult Analyzer::run() {
    if (!collect_signatures())
        return *error_;
    for (const auto &decl : program_.declarations) {
        const auto &fn = std::get<ast::FunctionDecl>(decl);
        if (!check_function(functions_.at(fn.name.name)))
            return *error_;
    }
    return std::move(info_);
}

bool Analyzer::fail(SemanticError code, SourceRange range, std::string message) {
    if (!error_)
        error_ = SemanticDiagnostic{code, program_.source_name, range, std::move(message)};
    return false;
}

bool Analyzer::collect_signatures() {
    throw std::logic_error("TODO: collect_signatures");
}

std::optional<SemanticType> Analyzer::value_type(const ast::Type & /*type*/) {
    throw std::logic_error("TODO: value_type");
}

} // namespace egg::detail
