#include "pch.h"
#include "PerkShare.h"
#include "CompanionTeam.h"
#include "PerkShareRules.h"
#include "Settings.h"
#include "TeamRoster.h"

#include "fusionframework/PerkSystem.h"

#include <format>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <vector>

namespace b21teams::perkshare {
namespace {
namespace perksystem = fusionframework::perksystem;
constexpr std::uint32_t kRecord = 'LEND';

std::mutex mutex;
// A perk's first rank -> the index (Ranks) of the rank Teams added and holds.
std::map<std::uint32_t, std::uint32_t> lent;
// A companion the tables miss -> its random perk's first rank: Fallout 4's chart, and the game of bShareGamePerks.
std::map<std::uint32_t, std::uint32_t> picks, gamePicks;
std::map<std::uint32_t, std::string> subtitles;
// Perk forms a held lend is on, for lentRanks.
std::set<std::uint32_t> lentForms;

// A rank: Fallout 4 and Skyrim chain one form per rank (nextPerk); FNV keeps every rank on one form.
struct Rank {
    RE::BGSPerk* form;
    std::uint8_t value;
};

std::vector<Rank> Ranks(RE::BGSPerk* first)
{
    std::vector<Rank> ranks;
    if (!first->nextPerk) {
        for (unsigned value = 1; value <= std::max<unsigned>(1, first->data.numRanks); ++value)
            ranks.push_back({first, static_cast<std::uint8_t>(value)});
        return ranks;
    }
    for (auto* perk = first; perk && ranks.size() < 255 && std::ranges::none_of(ranks, [&](const Rank& r) { return r.form == perk; });
         perk = perk->nextPerk)
        ranks.push_back({perk, 1});
    return ranks;
}

std::string_view Name(const RE::BGSPerk& perk) { return RE::TESFullName::GetFullName(perk); }

template <class T>
T* FormIn(const RE::BSScript::Variable* value)
{
    auto* game = RE::GameVM::GetSingleton();
    const auto vm = game ? game->GetVM() : nullptr;
    if (!vm || !value || !value->is<RE::BSScript::Object>()) return nullptr;
    const auto object = RE::BSScript::get<RE::BSScript::Object>(*value);
    if (!object) return nullptr;
    const auto& handles = vm->GetObjectHandlePolicy();
    const auto handle = object->GetHandle();
    if (!handles.IsHandleLoaded(handle)) return nullptr;
    return static_cast<T*>(handles.GetObjectForHandle(RE::BSScript::GetVMTypeID<T>(), handle));
}

// Playable first ranks. Fallout 4's chart lists the non-hidden ones; conversions write theirs hidden, so a game's
// pool is its plugin's playable perks.
std::vector<RE::BGSPerk*> BuildPool(const char* plugin)
{
    std::vector<RE::BGSPerk*> pool;
    auto* data = RE::TESDataHandler::GetSingleton();
    const auto* file = plugin && data ? data->LookupModByName(plugin) : nullptr;
    if (!data || (plugin && !file)) return pool;
    std::set<const RE::BGSPerk*> later;
    for (auto* perk : data->GetFormArray<RE::BGSPerk>())
        if (perk && perk->nextPerk) later.insert(perk->nextPerk);
    for (auto* perk : data->GetFormArray<RE::BGSPerk>())
        if (perk && perk->data.playable && !perk->data.trait && (plugin ? perk->GetFile(0) == file : !perk->data.hidden) &&
            !later.contains(perk) && !Name(*perk).empty())
            pool.push_back(perk);
    return pool;
}

const std::vector<RE::BGSPerk*>& Pool(const char* plugin)
{
    // Built once a game is loaded: Refresh runs only then.
    static std::map<std::string, std::vector<RE::BGSPerk*>> pools;
    const std::string key = plugin ? plugin : "";
    if (const auto found = pools.find(key); found != pools.end()) return found->second;
    return pools.emplace(key, BuildPool(plugin)).first->second;
}

// `plugin`: the game's (bShareGamePerks), null for Fallout 4's chart.
RE::BGSPerk* PerkFor(RE::Actor& actor, const char* plugin)
{
    if (const auto* npc = actor.GetNPC())
        for (const auto& [who, perk] : plugin ? std::span<const ChartPerk>{kGamePerks} : std::span<const ChartPerk>{kChartPerks})
            if (forms::LookupFormID(who.id, who.plugin) == npc->GetFormID())
                if (auto* found = forms::LookupForm<RE::BGSPerk>(perk.id, perk.plugin)) return found;
    const auto& pool = Pool(plugin);
    auto& pick = (plugin ? gamePicks : picks)[actor.GetFormID()];
    if (auto* kept = RE::TESForm::GetFormByID<RE::BGSPerk>(pick); kept && std::ranges::find(pool, kept) != pool.end()) return kept;
    if (pool.empty()) return nullptr;
    static std::mt19937 random{std::random_device{}()};
    auto* chosen = pool[std::uniform_int_distribution<std::size_t>(0, pool.size() - 1)(random)];
    pick = chosen->GetFormID();
    return chosen;
}

// The game whose perks a character on its own perk system is lent; null: Fallout 4's.
const char* LentGamePlugin()
{
    const auto* active = perksystem::Active();
    if (!active || perksystem::ModeOf(active) == perksystem::Mode::kFo4) return nullptr;
    for (const auto& game : kGamePlugins)
        if (std::string_view(game.system) == active) return game.plugin;
    return nullptr;
}

struct Offer {
    std::uint32_t actor;
    RE::BGSPerk *affinity, *chart;
};
struct Want {
    bool wanted, keep;
};
}

void Refresh()
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player) return;
    const auto toml = settings::Load();
    const auto* game = toml.GetBool("Companions", "bShareGamePerks", false) ? LentGamePlugin() : nullptr;
    const bool on = game || toml.GetBool("Companions", "bShareFo4Perks", false);
    std::lock_guard lock(mutex);
    std::vector<Offer> offers;
    std::map<RE::BGSPerk*, Want> chains;
    for (const auto& member : on ? team::Members() : std::vector<team::Member>{}) {
        auto* actor = member.role == companionteam::Role::Parallel ? nullptr : RE::TESForm::GetFormByID<RE::Actor>(member.formID);
        if (!actor) continue;
        Offer offer{member.formID, nullptr, PerkFor(*actor, game)};
        // A converted game's own scripts hand out its companion perks.
        if (const auto script = game ? nullptr : companionteam::BoundScript(*actor, "CompanionActorScript")) {
            offer.affinity = FormIn<RE::BGSPerk>(script->GetProperty("InfatuationPerk"));
            const auto* unlocked = companionteam::ScriptVariable(*script, "InfatuationPerkUnlocked");
            if (offer.affinity && unlocked && unlocked->is<bool>() && RE::BSScript::get<bool>(*unlocked)) chains[offer.affinity].keep = true;
            // Lent only at the affinity that earns it in the base game.
            static auto* affinity = forms::LookupForm<RE::ActorValueInfo>(0x0A1B80, "Fallout4.esm");  // CA_Affinity
            const auto* threshold = FormIn<RE::TESGlobal>(script->GetProperty("InfatuationThreshold"));
            if (offer.affinity && affinity && threshold && actor->GetActorValue(*affinity) >= threshold->value) chains[offer.affinity].wanted = true;
        }
        if (offer.chart) chains[offer.chart].wanted = true;
        offers.push_back(offer);
    }
    for (const auto& [first, index] : lent)
        if (auto* perk = RE::TESForm::GetFormByID<RE::BGSPerk>(first)) chains.try_emplace(perk);
    bool gaveBack{};
    std::map<RE::BGSPerk*, std::size_t> shown;
    lentForms.clear();
    for (const auto& [first, want] : chains) {
        const auto ranks = Ranks(first);
        std::vector<Held> held;
        for (const auto& [form, value] : ranks)
            held.push_back(player->GetPerkRank(form) >= value ? Held::Owned : perksystem::SetAsideRank(form) >= value ? Held::SetAside : Held::None);
        const auto saved = lent.find(first->GetFormID());
        const auto step = Plan(held, saved == lent.end() ? std::nullopt : std::optional<std::size_t>{saved->second}, want.wanted, want.keep);
        if (step.add) {
            const auto& [form, value] = ranks[*step.add];
            // A perk system that takes over the chart later must not set a lent rank aside as the player's.
            perksystem::Keep(form);
            player->AddPerk(form, value);
        }
        if (step.remove) {
            const auto& [form, value] = ranks[*step.remove];
            player->RemovePerk(form);
            if (value > 1) player->AddPerk(form, static_cast<std::uint8_t>(value - 1));
            gaveBack = true;
        }
        if (step.lent) {
            lent[first->GetFormID()] = static_cast<std::uint32_t>(*step.lent);
            lentForms.insert(ranks[*step.lent].form->GetFormID());
            shown[first] = *step.lent;
        } else lent.erase(first->GetFormID());
    }
    // An owning perk system's engine-gate grant may share a rank given back here; it adds its own again.
    if (gaveBack && perksystem::ChartOwner()) perksystem::Refresh();
    subtitles.clear();
    for (const auto& offer : offers) {
        std::string text;
        for (auto* perk : {offer.affinity, offer.chart}) {
            const auto rank = perk ? shown.find(perk) : shown.end();
            if (rank == shown.end()) continue;
            if (!text.empty()) text += " \xC2\xB7 ";
            text += Name(*perk);
            if (Ranks(perk).size() > 1) text += std::format(" {}", rank->second + 1);
        }
        if (!text.empty()) subtitles[offer.actor] = std::move(text);
    }
}

std::string Subtitle(std::uint32_t actor)
{
    std::lock_guard lock(mutex);
    const auto found = subtitles.find(actor);
    return found == subtitles.end() ? std::string{} : found->second;
}

std::uint8_t LentRanks(std::uint32_t perk)
{
    std::lock_guard lock(mutex);
    return lentForms.contains(perk) ? 1 : 0;
}

void Save(const F4SE::SerializationInterface* serial)
{
    std::lock_guard lock(mutex);
    if (lent.empty() && picks.empty() && gamePicks.empty()) return;
    bool ok = serial->OpenRecord(kRecord, 1);
    for (const auto* map : {&lent, &picks, &gamePicks}) {
        ok = ok && serial->WriteRecordData(static_cast<std::uint32_t>(map->size()));
        for (const auto& [key, value] : *map) ok = ok && serial->WriteRecordData(key) && serial->WriteRecordData(value);
    }
    if (!ok) spdlog::error("perk share: co-save write failed; lent perks stay on the player after loading this save");
}

bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t)
{
    if (type != kRecord) return false;
    std::lock_guard lock(mutex);
    lent.clear();
    picks.clear();
    gamePicks.clear();
    const auto read = [&](auto& value) { return serial->ReadRecordData(&value, sizeof(value)) == sizeof(value); };
    // `formValues`: values are FormIDs too (picks); lent holds rank indices.
    const auto readMap = [&](std::map<std::uint32_t, std::uint32_t>& map, bool formValues) {
        std::uint32_t entries{};
        if (!read(entries)) return false;
        for (std::uint32_t i = 0; i < entries; ++i) {
            std::uint32_t key{}, value{};
            if (!read(key) || !read(value)) return false;
            const auto resolvedKey = serial->ResolveFormID(key);
            const auto resolvedValue = formValues ? serial->ResolveFormID(value) : std::optional{value};
            if (resolvedKey && resolvedValue) map[*resolvedKey] = *resolvedValue;
        }
        return true;
    };
    if (version != 1 || !readMap(lent, false) || !readMap(picks, true) || !readMap(gamePicks, true))
        spdlog::error("perk share: co-save record v{} unreadable; perks lent in that save stay on the player", version);
    return true;
}

void Revert()
{
    std::lock_guard lock(mutex);
    lent.clear();
    picks.clear();
    gamePicks.clear();
    subtitles.clear();
    lentForms.clear();
}
}
