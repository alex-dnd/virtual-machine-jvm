#include "heap.h"

#include <iterator>
#include <utility>

namespace egg::vm::detail {

Heap::~Heap() {
    // Invalidate all records before destroying any nested owners during teardown.
    for (auto &entry : entries_)
        entry.owners = 0;
    for (auto &entry : entries_)
        entry.members.clear();
}

BufferId Heap::allocate(std::vector<Value> members) {
    if (free_head_ == no_entry) {
        const auto index = entries_.size();
        entries_.push_back(Entry{1, 1, std::move(members)});
        return {index, 1};
    }

    const auto index = free_head_;
    auto &entry = entries_[index];
    if (entry.members.capacity() >= members.size()) {
        entry.members.insert(entry.members.end(), std::make_move_iterator(members.begin()),
                             std::make_move_iterator(members.end()));
    } else {
        entry.members = std::move(members);
    }

    free_head_ = entry.next;
    entry.next = no_entry;
    entry.owners = 1;
    return {index, ++entry.generation};
}

void Heap::retain(BufferId id) {
    auto &entry = live_entry(id);
    if (entry.owners == std::numeric_limits<std::size_t>::max())
        throw HeapError("Too many owners of a heap block");
    ++entry.owners;
}

void Heap::release(BufferId id) noexcept {
    if (id.index >= entries_.size())
        return;
    auto &entry = entries_[id.index];
    if (entry.owners == 0 || entry.generation != id.generation)
        return;
    if (--entry.owners != 0)
        return;

    entry.next = pending_head_;
    pending_head_ = id.index;
    if (releasing_)
        return;

    releasing_ = true;
    while (pending_head_ != no_entry) {
        const auto index = pending_head_;
        auto &pending = entries_[index];
        pending_head_ = pending.next;
        pending.next = no_entry;

        // The block already has zero owners. Nested releases extend the pending list.
        pending.members.clear();
        if (pending.generation != std::numeric_limits<std::uint64_t>::max()) {
            pending.next = free_head_;
            free_head_ = index;
        }
    }
    releasing_ = false;
}

std::size_t Heap::owners(BufferId id) const { return live_entry(id).owners; }

const std::vector<Value> &Heap::read(BufferId id) const { return live_entry(id).members; }

std::vector<Value> &Heap::write_unique(BufferId id) {
    auto &entry = live_entry(id);
    if (entry.owners != 1)
        throw HeapError("Heap block does not have a unique owner");
    return entry.members;
}

const Heap::Entry &Heap::live_entry(BufferId id) const {
    if (id.index >= entries_.size())
        throw HeapError("Invalid heap block index");
    const auto &entry = entries_[id.index];
    if (entry.owners == 0 || entry.generation != id.generation)
        throw HeapError("Stale heap block identifier");
    return entry;
}

Heap::Entry &Heap::live_entry(BufferId id) {
    return const_cast<Entry &>(std::as_const(*this).live_entry(id));
}

} // namespace egg::vm::detail
