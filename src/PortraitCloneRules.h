#pragma once

#include <cstddef>
#include <vector>

namespace b21teams::portraitclone {
// Takes the links `drop` selects out of singly linked chains (an NiObjectNET's controllers) and puts them back.
// Each removed link is kept alive here. Restore relinks in reverse order, and only where the chain still reads as it
// was left; it returns how many links it could not put back.
template <class Ptr>
class Unlinked
{
public:
    template <class Drop>
    void From(Ptr& head, Drop drop)
    {
        for (auto* holder = &head; *holder;) {
            if (!drop(**holder)) {
                holder = &(*holder)->next;
                continue;
            }
            removed.push_back({holder, *holder});
            // Assigning releases the old link first; `next` is read before that.
            Ptr next = (*holder)->next;
            *holder = next;
        }
    }

    std::size_t Restore()
    {
        std::size_t missed{};
        for (auto it = removed.rbegin(); it != removed.rend(); ++it) {
            if (it->holder->get() == it->link->next.get()) *it->holder = it->link;
            else ++missed;
        }
        removed.clear();
        return missed;
    }

private:
    struct Removed {
        Ptr* holder;
        Ptr link;
    };
    std::vector<Removed> removed;
};
}
