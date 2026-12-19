// Значения классов (задача 8.1): раскладка полей и пустой объект для кадров конструирования.
// Контракт: docs/vm-values-and-heap.md, разделы «Значения» и «Общие операции Machine».

#include "machine.h"

namespace egg::vm::detail {

Id Machine::class_of(const Value &value) const {
    const Id type = value.type();
    if (type >= module_.types.size() || module_.types[type].kind != bytecode::TypeKind::Class)
        invalid("Expected a class object");
    return module_.types[type].reference;
}

// Объект получает тип класса из TYPES; поля добавляются по порядку объявления.
Value Machine::make_empty_object(Id class_id) {
    if (class_id >= module_.classes.size())
        invalid("Invalid class id");
    for (Id type = 0; type < module_.types.size(); ++type) {
        const auto &entry = module_.types[type];
        if (entry.kind == bytecode::TypeKind::Class && entry.reference == class_id)
            return Value::compound(type, heap_, {});
    }
    invalid("Class has no matching type");
}

} // namespace egg::vm::detail
