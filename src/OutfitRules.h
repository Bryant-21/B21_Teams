#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace b21teams::outfits {
enum Look : std::uint32_t { Combat, Town, Home, None };

constexpr Look Environment(bool home, bool fighting, bool safeTown)
{
    return home ? Home : fighting ? Combat : safeTown ? Town : None;
}

// Vanilla combat and mining helmets both cover HairTop, but lack ArmorTypeHelmet.
// A suit with an integrated headpiece also covers torso, hand or limb slots (33-45).
constexpr bool Helmet(std::uint32_t slots, bool armored)
{
    return armored && (slots & 1) && !(slots & 0xFFF8);
}

struct Piece {
    std::uint32_t form{}, source{}, unique{};
    bool operator==(const Piece& other) const
    {
        return form == other.form && source == other.source && unique == other.unique;
    }
};
using Outfit = std::vector<Piece>;
struct Wardrobe {
    std::array<Outfit, 3> sets;
    std::optional<bool> hide;
    Piece hidden;
    bool ExtraLayer(Piece piece, std::uint32_t slots, Look selected) const
    {
        if ((slots & (1U << 3)) || std::ranges::contains(sets[selected], piece)) return false;
        return std::ranges::any_of(sets, [piece](const Outfit& set) { return std::ranges::contains(set, piece); });
    }
    bool Empty() const
    {
        return !hide && !hidden.form && std::ranges::all_of(sets, [](const Outfit& set) { return set.empty(); });
    }
};

using Book = std::map<std::uint32_t, Wardrobe>;
struct Record {
    std::uint32_t actor, kind;
    Piece piece;
};
static_assert(sizeof(Record) == 20);

inline constexpr std::uint32_t kHidden = 3, kShow = 4, kHide = 5;

inline void Write(const Book& book, auto emit)
{
    for (const auto& [id, wardrobe] : book) {
        for (std::uint32_t i = 0; i < wardrobe.sets.size(); ++i)
            for (const auto piece : wardrobe.sets[i]) emit(Record{id, i, piece});
        if (wardrobe.hidden.form) emit(Record{id, kHidden, wardrobe.hidden});
        if (wardrobe.hide) emit(Record{id, *wardrobe.hide ? kHide : kShow, {}});
    }
}

inline void Read(Book& book, Record entry, auto resolve)
{
    const auto actor = resolve(entry.actor);
    if (!actor || entry.kind > kHide) return;
    if (entry.kind >= kShow) {
        book[*actor].hide = entry.kind == kHide;
        return;
    }
    const auto form = resolve(entry.piece.form);
    if (!form) return;
    entry.piece.form = *form;
    if (entry.piece.source) {
        const auto source = resolve(entry.piece.source);
        if (!source) return;
        entry.piece.source = *source;
    }
    auto& wardrobe = book[*actor];
    if (entry.kind == kHidden) wardrobe.hidden = entry.piece;
    else if (auto& set = wardrobe.sets[entry.kind]; set.size() < 32 && !std::ranges::contains(set, entry.piece))
        set.push_back(entry.piece);
}
}
