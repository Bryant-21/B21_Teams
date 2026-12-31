#include "pch.h"
#include "Outfits.h"
#include "OutfitRules.h"
#include "Api.h"
#include "CompanionTeam.h"
#include "TeamOptions.h"
#include "TeamRoster.h"

#include <mutex>
#include <set>

namespace b21teams::outfits {
namespace {
using companionteam::Role;
constexpr std::uint32_t kRecord = 'GEAR';
std::mutex mutex;
Book wardrobes;
std::set<std::uint32_t> sentHome;
std::map<std::uint32_t, Look> lastLook;

Wardrobe Current(std::uint32_t id)
{
    std::lock_guard lock(mutex);
    const auto it = wardrobes.find(id);
    return it == wardrobes.end() ? Wardrobe{} : it->second;
}

void Keep(std::uint32_t id, Wardrobe wardrobe)
{
    std::lock_guard lock(mutex);
    if (wardrobe.Empty()) wardrobes.erase(id);
    else wardrobes[id] = std::move(wardrobe);
}

bool Eligible(Role role) { return role == Role::Light || role == Role::Lead; }

bool Available(RE::Actor& actor)
{
    return !actor.IsDead(false) && !actor.IsDisabled() && !actor.GetCurrentScene() && actor.inventoryList &&
        !api::Owns(&actor) && !companionteam::InVehicle(actor) && !RE::PowerArmor::ActorInPowerArmor(actor);
}

bool SafeTown(RE::PlayerCharacter& player)
{
    static auto* settlement = forms::LookupForm<RE::BGSKeyword>(0x022611, "Fallout4.esm");
    static auto* workshop = forms::LookupForm<RE::BGSKeyword>(0x083C9A, "Fallout4.esm");
    auto* cell = player.GetParentCell();
    auto* world = RE::TES::GetSingleton();
    if (!cell || !world) return false;
    if (!cell->IsInterior()) {
        auto* place = player.GetCurrentLocation();
        if (!place || !((settlement && place->HasKeyword(settlement)) || (workshop && place->HasKeyword(workshop)))) return false;
    }
    std::vector<RE::NiPointer<RE::Actor>> nearby;
    const auto collect = [&](RE::TESObjectREFR* ref) {
        auto* other = ref ? ref->As<RE::Actor>() : nullptr;
        if (other && other != &player) nearby.emplace_back(other);
        return RE::BSContainer::ForEachResult::kContinue;
    };
    if (cell->IsInterior()) cell->ForEachReference(collect);
    else world->ForEachReferenceInRange(&player, 4000.0F, collect);
    return std::ranges::none_of(nearby, [&](const auto& other) {
        return !other->IsDisabled() && !other->IsDead(true) && other->GetHostileToActor(&player);
    });
}

std::uint32_t Slots(Piece piece)
{
    const auto* armor = RE::TESForm::GetFormByID<RE::TESObjectARMO>(piece.form);
    return armor ? armor->bipedModelData.bipedObjectSlots : 0;
}

void Apparel(RE::Actor& actor, std::uint32_t filter, auto visit)
{
    auto* power = RE::PowerArmor::GetArmorKeyword();
    RE::BSAutoReadLock lock{actor.inventoryList->rwLock};
    for (auto& item : actor.inventoryList->data) {
        if (!item.object || (filter && item.object->GetFormID() != filter)) continue;
        auto* armor = item.object->As<RE::TESObjectARMO>();
        if (!armor || !armor->GetPlayable(nullptr) || (power && armor->HasKeyword(power))) continue;
        std::uint32_t index{};
        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++index) {
            if ((!filter && !stack->IsEquipped()) || !stack->count || item.IsQuestObject(index)) continue;
            const auto* uid = stack->extra ? stack->extra->GetByType<RE::ExtraUniqueID>() : nullptr;
            const Piece piece{armor->GetFormID(), uid ? uid->baseID : 0, uid ? uid->uniqueID : 0U};
            if (!visit(piece, item, index, stack->IsEquipped())) return;
        }
    }
}

Outfit Worn(RE::Actor& actor)
{
    Outfit worn;
    Apparel(actor, 0, [&](Piece piece, auto&, auto, bool) {
        worn.push_back(piece);
        return true;
    });
    return worn;
}

// A change can re-order stacks. Resolve the current index on each call, then release the inventory lock before equipping.
bool Equip(RE::Actor& actor, Piece piece, bool wear)
{
    auto* manager = RE::ActorEquipManager::GetSingleton();
    if (!manager) return false;
    RE::TESBoundObject* object{};
    RE::BSTSmartPointer<RE::TBO_InstanceData> instance;
    std::uint32_t index{};
    bool equipped{};
    Apparel(actor, piece.form, [&](Piece key, RE::BGSInventoryItem& item, std::uint32_t i, bool worn) {
        if (key != piece) return true;
        object = item.object;
        index = i;
        equipped = worn;
        instance.reset(item.GetInstanceData(index));
        return !worn;
    });
    if (!object) return false;
    if (wear == equipped) return true;
    const RE::BGSObjectInstance selected{object, instance.get()};
    if (wear) return manager->EquipObject(&actor, selected, index, 1, nullptr, false, false, false, true, false);
    return manager->UnequipObject(&actor, &selected, 1, nullptr, index, false, false, false, true, nullptr);
}

bool Wear(RE::Actor& actor, Wardrobe& wardrobe, Look look)
{
    const auto& set = wardrobe.sets[look];
    if (set.empty()) return false;
    bool any = false, complete = true;
    for (const auto piece : set) {
        if (Equip(actor, piece, true)) any = true;
        else complete = false;
    }
    if (complete) {
        wardrobe.hidden = {};
        // A town shirt may leave combat armor layered over it. Only remove extras from another saved set.
        for (const auto piece : Worn(actor))
            if (wardrobe.ExtraLayer(piece, Slots(piece), look)) Equip(actor, piece, false);
    }
    return any;
}

void HelmetVisibility(RE::Actor& actor, Wardrobe& wardrobe, bool hide)
{
    if (!hide && !wardrobe.hidden.form) return;
    const auto worn = Worn(actor);
    if (hide) {
        static auto* helmet = forms::LookupForm<RE::BGSKeyword>(0x12EEE9, "Fallout4.esm");
        for (const auto piece : worn) {
            const auto* armor = RE::TESForm::GetFormByID<RE::TESObjectARMO>(piece.form);
            if (armor && Helmet(armor->bipedModelData.bipedObjectSlots, armor->armorData.rating ||
                (helmet && armor->HasKeyword(helmet))) && Equip(actor, piece, false)) wardrobe.hidden = piece;
        }
    } else {
        const auto slots = Slots(wardrobe.hidden);
        if (std::ranges::none_of(worn, [slots](Piece piece) { return (Slots(piece) & slots) != 0; }))
            Equip(actor, wardrobe.hidden, true);
        wardrobe.hidden = {};
    }
}

void Dress(RE::Actor& actor, const companionteam::TeamOptions& options, std::optional<bool>& safeTown,
    bool home, int order = -1, bool group = false)
{
    const auto id = actor.GetFormID();
    auto wardrobe = Current(id);
    if (!options.memberOutfits && !wardrobe.hidden.form) return;
    if (order < 0 && wardrobe.Empty() && !options.hideHelmetOutOfCombat) return;
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || !Available(actor)) {
        if (order >= 0 && !group) companionteam::Notice("$B21_Teams_OutfitUnavailable", id);
        return;
    }
    const bool fight = actor.IsInCombat() || (!home && (player->GetWeaponMagicDrawn() || player->IsInCombat()));
    const bool automatic = options.memberOutfits && options.autoSwitchOutfits;
    if (!home && !fight && automatic && !safeTown && !wardrobe.sets[Town].empty()) safeTown = SafeTown(*player);
    const auto look = Environment(home, fight, safeTown.value_or(false));
    if (home) HelmetVisibility(actor, wardrobe, false);
    if (order >= 0 && order <= 2) {
        if (!Wear(actor, wardrobe, static_cast<Look>(order)) && !group)
            companionteam::Notice(wardrobe.sets[order].empty() ? "$B21_Teams_OutfitEmpty" : "$B21_Teams_OutfitUnavailable", id);
    } else if (order >= 3 && order <= 5) {
        auto worn = Worn(actor);
        if (worn.empty()) {
            companionteam::Notice("$B21_Teams_OutfitUnavailable", id);
            return;
        }
        wardrobe.sets[order - 3] = std::move(worn);
        companionteam::Notice("$B21_Teams_OutfitSaved", id);
    } else if (order == 6) {
        wardrobe.hide = !wardrobe.hide.value_or(options.hideHelmetOutOfCombat);
    } else if (automatic && look != None && (home || !lastLook.contains(id) || lastLook[id] != look)) {
        Wear(actor, wardrobe, look);
    }
    if (automatic && !home) lastLook[id] = look;
    else lastLook.erase(id);
    if (!home) HelmetVisibility(actor, wardrobe, options.memberOutfits && !fight && wardrobe.hide.value_or(options.hideHelmetOutOfCombat));
    Keep(id, std::move(wardrobe));
}
}

void Bind(RE::BSScript::IVirtualMachine* vm)
{
    vm->BindNativeMethod("B21:B21_Teams_Native", "OutfitHome", +[](std::monostate, RE::Actor* actor) {
        if (!actor) return;
        std::lock_guard lock(mutex);
        sentHome.insert(actor->GetFormID());
    });
}

void Update()
{
    const auto options = companionteam::Options();
    if (!options.memberOutfits || !options.autoSwitchOutfits) lastLook.clear();
    std::set<std::uint32_t> home, hidden;
    {
        std::lock_guard lock(mutex);
        home.swap(sentHome);
        if (wardrobes.empty() && !(options.memberOutfits && options.hideHelmetOutOfCombat)) return;
        for (const auto& [id, wardrobe] : wardrobes)
            if (wardrobe.hidden.form) hidden.insert(id);
    }
    const auto members = team::Members();
    std::optional<bool> town;
    for (auto id : home) {
        auto* actor = RE::TESForm::GetFormByID<RE::Actor>(id);
        if (actor && !(actor->niFlags.flags & (1U << 26))) Dress(*actor, options, town, true);
    }
    // Vanilla dismissals bypass SendHome. Restore only the helmet Teams took off.
    for (auto id : hidden) {
        if (home.contains(id)) continue;
        const auto tracked = std::ranges::find(members, id, &team::Member::formID);
        if (tracked != members.end() && (options.memberOutfits || !Eligible(tracked->role))) continue;
        auto* actor = RE::TESForm::GetFormByID<RE::Actor>(id);
        if (!actor || !Available(*actor)) continue;
        auto wardrobe = Current(id);
        HelmetVisibility(*actor, wardrobe, false);
        Keep(id, std::move(wardrobe));
    }
    if (!options.memberOutfits) return;
    for (const auto& member : members) {
        if (!Eligible(member.role) || home.contains(member.formID)) continue;
        auto* actor = RE::TESForm::GetFormByID<RE::Actor>(member.formID);
        if (actor && actor->Get3D()) Dress(*actor, options, town, false);
    }
    std::erase_if(lastLook, [&](const auto& pair) { return !std::ranges::contains(members, pair.first, &team::Member::formID); });
}

void Order(RE::Actor& actor, int kind, bool group)
{
    const auto options = companionteam::Options();
    if (!options.memberOutfits || kind < 0 || kind > 6) return;
    for (const auto& member : team::Members()) {
        if (member.formID != actor.GetFormID() || !Eligible(member.role)) continue;
        std::optional<bool> town;
        Dress(actor, options, town, false, kind, group);
        return;
    }
}

bool HideHelmet(RE::Actor& actor)
{
    return Current(actor.GetFormID()).hide.value_or(companionteam::Options().hideHelmetOutOfCombat);
}

void Clear()
{
    std::lock_guard lock(mutex);
    lastLook.clear();
    sentHome.clear();
}

void Save(const F4SE::SerializationInterface* serial)
{
    std::lock_guard lock(mutex);
    if (wardrobes.empty()) return;
    bool ok = serial->OpenRecord(kRecord, 1);
    Write(wardrobes, [&](const Record& record) { ok = ok && serial->WriteRecordData(record); });
    if (!ok) spdlog::error("companion outfits: co-save write failed");
}

bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length)
{
    if (type != kRecord) return false;
    if (version != 1 || length % sizeof(Record)) {
        spdlog::warn("companion outfits: unreadable co-save (version {}, {} bytes)", version, length);
        return true;
    }
    Book saved;
    for (std::size_t offset = 0; offset < length; offset += sizeof(Record)) {
        Record record{};
        if (serial->ReadRecordData(&record, sizeof(record)) != sizeof(record)) return true;
        Read(saved, record, [serial](std::uint32_t id) { return serial->ResolveFormID(id); });
    }
    std::lock_guard lock(mutex);
    wardrobes = std::move(saved);
    return true;
}

void Revert()
{
    std::lock_guard lock(mutex);
    wardrobes.clear();
}
}
