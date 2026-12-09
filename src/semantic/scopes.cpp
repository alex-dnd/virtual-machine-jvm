#include "analyzer.h"

#include <stdexcept>

namespace egg::detail {

bool Analyzer::declare_local(const ast::Identifier &name, SemanticType type) {
    // чекаем на конфликт с активными именами (в текущих областях видимости)
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
        if (it->find(name.name) != it->end()) {
            return fail(SemanticError::DuplicateName, name.range, "Local name already declared");
        }
    }

    // чекаем на конфликт с глобальными функциями
    if (functions_.find(name.name) != functions_.end()) {
        return fail(SemanticError::DuplicateName, name.range, "Name conflicts with global function");
    }

    // чекаем на конфликт с зарезервированными именами Egg
    static const std::unordered_map<std::string, bool> reserved = {
        {"main", true}, {"print", true}, {"println", true}, 
        {"read_int", true}, {"read_line", true}, {"exit", true}
    };
    if (reserved.find(name.name) != reserved.end()) {
        return fail(SemanticError::DuplicateName, name.range, "Name is reserved");
    }

    // если ПрЕтЕнЗиЙ нет ну тогда создаем слот и записываем в текущую (внутреннюю е мае) область
    // Для тупы....кхм, умных, в задании сказано: "в конце check_function() ... Запись в info_.local_slots для идентификатора объявления."
    // а также: "новый слот next_slot_++, без переиспользования внутри функции". ----> братан, все сделано четенько, как и прописано
    if (scopes_.empty()) {
        return fail(SemanticError::InvalidControlFlow, name.range, "Local declaration outside function");
    }

    std::size_t slot = next_slot_++;
    scopes_.back()[name.name] = LocalBinding{type, slot};
    info_.local_slots[&name] = slot;

    return true;
}

bool Analyzer::check_function(const Signature &function) {
    // сброс контекста для новой функции, пон?
    scopes_.clear();
    scopes_.emplace_back(); // ЭТО ЧЕ? -> открываем глобальную область видимости функции
    next_slot_ = 0;
    return_type_ = function.result;

    // А ТУТ ЧЕ? -> добавляем параметры в область видимости (слоты 0, 1, ...)
    for (const auto &param : function.declaration->parameters) {
        // Тип параметра уже проверен в collect_signatures, берем из сигнатуры
        auto param_type_opt = value_type(param.type);
        if (!param_type_opt) return false; // ошибка уже записана, ДА НУ, прикинь
        
        if (!declare_local(param.name, *param_type_opt)) {
            return false;
        }
    }

    // А ЗДЕСЬ проверяем тело функции (вызов метода Леши block)
    // в этом analyzer.h он объявлен как: std::optional<Flow> block(const ast::Block &body);
    auto flow = block(function.declaration->body);
    if (!flow) return false; // ошибка уже записана, так что да

    // проверОЧКА достижимости конца тела для функций с результатом
    if (return_type_ != SemanticType::Void && *flow == Flow::FallsThrough) {
        // А? диапазон берем от начала тела (или всей функции)
        return fail(SemanticError::InvalidControlFlow, function.declaration->range, 
                    "Function with return type must end with return");
    }

    return true;
}

std::optional<LocalBinding> Analyzer::lookup_local(const ast::Identifier &name) {
    // ищем от внутренней области к внешней, да? да? да? 
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
        auto found = it->find(name.name);
        if (found != it->end()) {
            // емаааа, нашли! быстрее записываем слот для этого конкретного обращения
            info_.local_slots[&name] = found->second.slot;
            return found->second;
        }
    }

    // не нашли — ну пздц, ошибка UnknownName
    fail(SemanticError::UnknownName, name.range, "Unknown local name");
    return std::nullopt;
}

} // namespace egg::detail
