#ifndef EGG_INTERNAL_HEAP_H
#define EGG_INTERNAL_HEAP_H

#include "value.h"

#include <deque>
#include <limits>
#include <stdexcept>

namespace egg::vm::detail {

class HeapError : public std::logic_error {
public:
    using std::logic_error::logic_error;
};

class Heap {
public:
    Heap() = default;
    Heap(const Heap &) = delete;
    Heap &operator=(const Heap &) = delete;
    Heap(Heap &&) = delete;
    Heap &operator=(Heap &&) = delete;
    ~Heap();

    BufferId allocate(std::vector<Value> members);
    void retain(BufferId id);
    void release(BufferId id) noexcept;
    std::size_t owners(BufferId id) const;
    const std::vector<Value> &read(BufferId id) const;
    std::vector<Value> &write_unique(BufferId id);

private:
    static constexpr auto no_entry = std::numeric_limits<std::size_t>::max();

    struct Entry {
        std::uint64_t generation;
        std::size_t owners;
        std::vector<Value> members;
        std::size_t next = no_entry;
    };

    const Entry &live_entry(BufferId id) const;
    Entry &live_entry(BufferId id);

    std::deque<Entry> entries_;
    std::size_t free_head_ = no_entry;
    std::size_t pending_head_ = no_entry;
    bool releasing_ = false;
};

} // namespace egg::vm::detail

#endif
