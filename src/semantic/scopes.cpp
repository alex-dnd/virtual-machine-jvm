#include "analyzer.h"

#include <stdexcept>

namespace egg::detail {

bool Analyzer::check_function(const Signature & /*function*/) {
    throw std::logic_error("TODO: check_function");
}

bool Analyzer::declare_local(const ast::Identifier & /*name*/, SemanticType /*type*/) {
    throw std::logic_error("TODO: declare_local");
}

std::optional<LocalBinding> Analyzer::lookup_local(const ast::Identifier & /*name*/) {
    throw std::logic_error("TODO: lookup_local");
}

} // namespace egg::detail
