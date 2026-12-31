#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace b21teams::companionteam {

inline constexpr int kMaxSlots = 16;

struct FormKey {
    std::string plugin;
    std::uint32_t id{};
    auto operator<=>(const FormKey&) const = default;
};

inline std::string_view Trim(std::string_view text)
{
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
    return text;
}

// "ObjectID:Plugin"; the plugin is lowercased.
inline std::optional<FormKey> ParseFormKey(std::string_view text)
{
    text = Trim(text);
    const auto colon = text.find(':');
    if (colon == std::string_view::npos) return std::nullopt;
    const auto id = Trim(text.substr(0, colon));
    const auto plugin = Trim(text.substr(colon + 1));
    std::uint32_t value{};
    const auto [end, error] = std::from_chars(id.data(), id.data() + id.size(), value, 16);
    if (id.empty() || plugin.empty() || error != std::errc{} || end != id.data() + id.size() || value > 0xFFFFFF)
        return std::nullopt;
    std::string lower{plugin};
    std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return FormKey{std::move(lower), value};
}

// sTeamIgnore: comma-separated FormKeys; bad entries go to `errors`.
inline std::vector<FormKey> ParseList(std::string_view text, std::vector<std::string>& errors)
{
    std::vector<FormKey> keys;
    while (!text.empty()) {
        const auto comma = text.find(',');
        if (const auto item = Trim(text.substr(0, comma)); !item.empty()) {
            if (const auto key = ParseFormKey(item)) keys.push_back(*key);
            else errors.emplace_back(item);
        }
        if (comma == std::string_view::npos) break;
        text.remove_prefix(comma + 1);
    }
    return keys;
}
// The game and its DLC; Creations count as mods.
inline bool GameFile(std::string_view file)
{
    return file.size() == 12 ? _strnicmp(file.data(), "Fallout4.esm", 12) == 0 :
        file.size() > 7 && _strnicmp(file.data(), "DLC", 3) == 0 && _strnicmp(file.data() + file.size() - 4, ".esm", 4) == 0;
}

using SlotFills = std::array<std::uint32_t, kMaxSlots>;

// Slot k keeps its follower in alias 2k and its wait marker in 2k + 1 on the team quest (000800).
constexpr unsigned FollowerAlias(int slot) { return static_cast<unsigned>(slot) * 2; }
constexpr unsigned MarkerAlias(int slot) { return static_cast<unsigned>(slot) * 2 + 1; }

constexpr int SlotCount(bool multiple, int setting) { return multiple ? std::clamp(setting, 1, kMaxSlots) : 1; }

constexpr int FreeSlot(const SlotFills& fills, int count)
{
    for (int slot = 0; slot < std::min(count, kMaxSlots); ++slot)
        if (!fills[static_cast<std::size_t>(slot)]) return slot;
    return -1;
}

constexpr int SlotOf(const SlotFills& fills, std::uint32_t actor)
{
    for (int slot = 0; actor && slot < kMaxSlots; ++slot)
        if (fills[static_cast<std::size_t>(slot)] == actor) return slot;
    return -1;
}

enum class Swap { NotOurs, Suppress, TeamFull };
enum class Dismissed { Companion, Dogmeat };

// What the guard read from the Papyrus stack at a settlement picker or dismissal message.
struct SwapContext {
    bool enabled{};
    bool insideSetCall{};
    bool dogmeatCall{};
    std::uint32_t newcomer{};
    Dismissed dismissed{Dismissed::Companion};
    std::uint32_t dismissedActor{};
    SlotFills fills{};
    int slots{1};
};

constexpr Swap DecideSwap(const SwapContext& context)
{
    if (!context.enabled || !context.insideSetCall || !context.dismissedActor ||
        context.newcomer == context.dismissedActor) return Swap::NotOurs;
    // Dogmeat and the lead have their own vanilla slots, so keeping either never needs a light slot.
    if (context.dismissed == Dismissed::Dogmeat || context.dogmeatCall) return Swap::Suppress;
    // A light companion promoted to lead frees its slot for the old lead.
    if (FreeSlot(context.fills, context.slots) >= 0 || SlotOf(context.fills, context.newcomer) >= 0)
        return Swap::Suppress;
    return Swap::TeamFull;
}

// Values are what B21_Teams_Native.TakePending returns to the helper script.
enum class Pending : std::int32_t { None = 0, KeepLight = 1, RestoreDogmeat = 2, RestoreLead = 3 };

constexpr Pending PendingFor(const SwapContext& context)
{
    if (DecideSwap(context) != Swap::Suppress) return Pending::None;
    if (context.dismissed == Dismissed::Dogmeat) return Pending::RestoreDogmeat;
    return context.dogmeatCall ? Pending::RestoreLead : Pending::KeepLight;
}

// A swap whose CompanionChange event never arrives must not keep its actor forever, so a record is
// taken once and lapses after kLifetime seconds.
class PendingBook {
public:
    static constexpr double kLifetime = 30.0;

    void Record(std::uint32_t actor, Pending pending, double now)
    {
        if (!actor) return;
        if (pending == Pending::None) entries.erase(actor);
        else entries[actor] = {pending, now};
    }

    Pending Take(std::uint32_t actor, double now)
    {
        const auto found = entries.find(actor);
        if (found == entries.end()) return Pending::None;
        const auto [pending, recorded] = found->second;
        entries.erase(found);
        return now - recorded <= kLifetime ? pending : Pending::None;
    }

    void Clear() { entries.clear(); }

    // For the co-save: a save made between a suppressed dismissal and its handler must keep the record.
    std::vector<std::pair<std::uint32_t, Pending>> Live(double now) const
    {
        std::vector<std::pair<std::uint32_t, Pending>> live;
        for (const auto& [actor, entry] : entries)
            if (now - entry.second <= kLifetime) live.emplace_back(actor, entry.first);
        return live;
    }

private:
    std::map<std::uint32_t, std::pair<Pending, double>> entries;
};

enum class Role : std::uint8_t { Lead, Dogmeat, Light, Parallel };

// Package 000806 is the unconditioned medium follow, also used by other mods' allies.
constexpr int FollowProfile(std::string_view distance, bool stagger, int slot)
{
    const int group = distance == "close" ? 4 : distance == "far" ? 8 : 0;
    return group + (stagger ? slot % 4 : 0);
}

constexpr bool CanUnstick(Role role, bool includeLead, bool owned, bool sameSpace, bool busy,
    float distanceSquared, int threshold, double secondsSinceMove)
{
    return role != Role::Parallel && (role == Role::Light || includeLead) && !owned && sameSpace && !busy &&
           distanceSquared > static_cast<float>(threshold * threshold) && secondsSinceMove >= 10.0;
}

template <class Row>
void SortRows(std::vector<Row>& rows)
{
    std::ranges::stable_sort(rows, {}, [](const Row& row) { return std::pair{static_cast<int>(row.role), row.slot}; });
}

enum class Target { Nothing, AlreadyLead, MakeLead, Ally, OwnSystem };

struct TargetFacts {
    bool member{};
    Role role{Role::Parallel};
    bool companionScript{}, ally{}, dead{}, disallowed{};
};

constexpr Target ClassifyTarget(const TargetFacts& facts)
{
    if (!facts.member || facts.dead) return Target::Nothing;
    if (facts.role == Role::Lead) return Target::AlreadyLead;
    if (facts.role == Role::Dogmeat) return Target::Nothing;
    if (facts.ally) return Target::Ally;
    if (facts.role == Role::Parallel) return Target::OwnSystem;
    // A recruited settler has no companion script, so the vanilla lead slot can't take them.
    if (!facts.companionScript) return Target::Ally;
    if (facts.disallowed) return Target::Nothing;
    return Target::MakeLead;
}

// A teammate nobody moves any more, because someone else took the game's one alias or the mod that held them is gone.
// The team keeps them (TeamScript.KeepStranded).
struct StrandedFacts {
    bool companion{}, teammate{}, wasCompanion{}, owned{};
    // Another quest makes them follow the player.
    bool held{};
};

constexpr bool Stranded(const StrandedFacts& facts)
{
    return facts.companion && facts.teammate && facts.wasCompanion && !facts.owned && !facts.held;
}

// Followers that never become teammates, such as pets. People who follow the player for a quest stay out.
struct PetFacts {
    bool follows{}, person{}, hostile{};
};

constexpr bool Pet(const PetFacts& facts) { return facts.follows && !facts.person && !facts.hostile; }

// A pet that fights, waits or lags behind has no follow target for a while.
constexpr bool PetStays(double lastFollowed, double now) { return now - lastFollowed <= 60.0; }

// [Companions] bRecruitSettlers: a settler the player may take into a light slot. Companions join through their own
// dialogue; an alias that makes them essential or a quest object means a quest still needs them where they are.
struct RecruitFacts {
    bool enabled{}, settler{}, member{}, companion{}, child{}, hostile{}, dead{}, scene{}, questLocked{}, disallowed{},
        owned{};
};

constexpr bool CanRecruit(const RecruitFacts& facts)
{
    return facts.enabled && facts.settler && !facts.member && !facts.companion && !facts.child && !facts.hostile &&
        !facts.dead && !facts.scene && !facts.questLocked && !facts.disallowed && !facts.owned;
}

// Vanilla DismissCompanion ignores everyone but the lead, so the team empties a light slot itself.
struct SlotHealth {
    bool dead{}, disabled{}, disallowed{}, leftPermanently{}, beyondCount{};
    // Switched off, the one remaining slot keeps only a member another mod owns.
    bool switchedOff{}, ally{};
};

constexpr bool MustLeave(const SlotHealth& health)
{
    return health.dead || health.disabled || health.disallowed || health.leftPermanently || health.beyondCount ||
        (health.switchedOff && !health.ally);
}

struct CatchUpFacts {
    Role role{Role::Parallel};
    bool waiting{}, listedFollower{}, sameSpace{}, dead{}, disabled{};
    // In a B21_Vehicles seat: B21_Vehicles brings its riders along, and a move would unseat them.
    bool inVehicle{};
};

// Parallel teammates run their own follow AI, so they come along only when the engine lists them as following.
constexpr bool ShouldCatchUp(const CatchUpFacts& facts)
{
    if (facts.sameSpace || facts.waiting || facts.dead || facts.disabled || facts.inVehicle) return false;
    return facts.role != Role::Parallel || facts.listedFollower;
}

// Catch-up follows moves a mod announced through ExpectArrival (respawn, raids), and doors that brought only part of the
// team (StragglersDue). Quests that teleport the player without companions (the Institute, memory sequences) are left alone.
constexpr bool ArrivalExpected(double armedAt, double now)
{
    return armedAt > 0.0 && now >= armedAt && now - armedAt <= 120.0;
}

// The engine gets a few seconds to bring followers through a door before the rest are moved.
constexpr bool StragglersDue(double landedAt, double now, bool memberArrived)
{
    return landedAt > 0.0 && memberArrived && now - landedAt >= 5.0 && now - landedAt <= 30.0;
}

constexpr bool AnnounceLead(std::uint32_t before, std::uint32_t after, bool enabled)
{
    return enabled && before && after && before != after;
}

// Who a vanilla pickup scene (COMCodsworthPickUpScene and the like) sees as it starts, before SetCompanion runs.
struct PickupFacts {
    bool enabled{};
    std::uint32_t recruit{}, lead{}, dogmeat{};
    SlotFills fills{};
    int slots{1};
};

// The scene's goodbye phases speak for the lead and Dogmeat as if the recruit sent them home. The team keeps Dogmeat,
// and keeps the lead unless the team is full.
constexpr bool QuietPickup(const PickupFacts& facts)
{
    if (!facts.enabled) return false;
    if (facts.dogmeat) return true;
    return DecideSwap({true, true, false, facts.recruit, Dismissed::Companion, facts.lead, facts.fills, facts.slots}) ==
        Swap::Suppress;
}

// Those phases need the old companion within CA_InterjectionDistance; no distance is below this one.
inline constexpr float kQuietInterjection = -2121.0F;

// Globals are saved, so a save made while a pickup scene was quiet would keep every interjection off.
constexpr float InterjectionAfterLoad(float saved, float original)
{
    return saved == kQuietInterjection ? original : saved;
}

// How a member the player ordered into a vehicle takes an order. Whoever is told to wait with everyone waits in it.
enum class VehicleReply : std::uint8_t { Usual, Leave, Stay };
constexpr VehicleReply ReplyFromVehicle(bool ordered, bool follow, bool wait, bool toThemAlone)
{
    if (!ordered || (!follow && !wait)) return VehicleReply::Usual;
    return follow || toThemAlone ? VehicleReply::Leave : VehicleReply::Stay;
}

}
