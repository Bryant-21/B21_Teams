#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace b21teams::affinity {
// Normal: vanilla. Off: player actions leave affinity alone. LikesOnly: disapproval is dropped. Flipped: approval and
// disapproval swap, same size.
enum class Mode : std::uint8_t { Normal, Off, LikesOnly, Flipped };
inline constexpr std::array<const char*, 4> kValues{"normal", "off", "likes", "flipped"};
inline constexpr std::array<const char*, 4> kLabels{"Normal", "Off", "Likes only", "Flipped"};

constexpr Mode Parse(std::string_view value)
{
    for (std::size_t i = 0; i < kValues.size(); ++i)
        if (value == kValues[i]) return static_cast<Mode>(i);
    return Mode::Normal;
}

// A member's own choice wins; none follows the team default.
constexpr Mode Effective(std::optional<Mode> own, Mode team) { return own.value_or(team); }

constexpr bool SameName(std::string_view a, std::string_view b)
{
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
        if (lower(a[i]) != lower(b[i])) return false;
    }
    return true;
}

// The Papyrus functions that call CompanionActorScript.ModAffinity for something the player did: affinity events, the
// lead's time together, and the team's time together for light members. SetAffinity (quest kick-outs, story bumps)
// and the murder confrontation keep their vanilla amounts, so story thresholds still land.
constexpr bool PlayerDriven(std::string_view caller)
{
    for (const auto name : {"TryToModAffinity", "TryToSetTraitValues", "HandleWithPlayer", "AdventureTogether"})
        if (SameName(caller, name)) return true;
    return false;
}

constexpr float Adjust(Mode mode, float amount)
{
    switch (mode) {
    case Mode::Off: return 0.0F;
    case Mode::LikesOnly: return amount < 0.0F ? 0.0F : amount;
    case Mode::Flipped: return -amount;
    default: return amount;
    }
}

// What becomes of an "X liked that" message whose event carries `disposition` (CA_Event_Likes 15, Hates -35, ...).
enum class Note : std::uint8_t { Show, Hide, Opposite };
constexpr Note ForMessage(Mode mode, float disposition)
{
    switch (mode) {
    case Mode::Off: return Note::Hide;
    case Mode::LikesOnly: return disposition < 0.0F ? Note::Hide : Note::Show;
    case Mode::Flipped: return disposition != 0.0F ? Note::Opposite : Note::Show;
    default: return Note::Show;
    }
}
}
