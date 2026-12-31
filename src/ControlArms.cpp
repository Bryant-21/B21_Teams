#include "pch.h"
#include "ControlArms.h"
#include "Control.h"
#include "ControlRig.h"
#include "GameIDs.h"
#include "fusionframework/FileSize.h"
#include "fusionframework/Hooks.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <optional>
#include <vector>

namespace b21teams::control {
namespace {
struct Held {
    RE::TESBoundObject* object{};
    RE::BSTSmartPointer<RE::TBO_InstanceData> instance;
};

struct Arms {
    bool shown{}, culled{}, drawn{}, alert{}, reloading{};
    RE::TESBoundObject* mirrored{};
    RE::TESBoundObject* copy{};
    RE::TESObjectARMO* sleeves{};
    std::optional<Held> own;
    std::vector<Held> gloves;
} arms;

// Our copies come and go without "added" and "removed" lines or pickup sounds.
using Quiet = RE::PlayerCharacter::ScopedInventoryChangeMessageContext;

constexpr std::uint32_t kHands = (1u << 4) | (1u << 5);  // biped slots 34 and 35

struct Sleeves {
    std::uint32_t race, armor;
    const char* mesh;
};

// Synth races get the hands-slot armor whose ARMA carries their first-person arms; everyone else keeps the player's.
// The meshes ship with Fusion Framework; without them the armor would leave the player with no hands at all.
RE::TESObjectARMO* SleevesFor(const RE::Actor& member)
{
    static constexpr std::array<Sleeves, 3> kSleeves{{{0x0E8D09, 0x000943, "Meshes\\FusionFramework\\1stPerson\\SynthGen1Arms.nif"},
        {0x10BD65, 0x000944, "Meshes\\FusionFramework\\1stPerson\\SynthGen2Arms.nif"},
        {0x2261A4, 0x000945, "Meshes\\FusionFramework\\1stPerson\\ValentineArms.nif"}}};
    const auto race = member.race ? member.race->GetFormID() : 0;
    const auto found = std::ranges::find(kSleeves, race, &Sleeves::race);
    if (found == kSleeves.end()) return nullptr;
    if (!fusionframework::files::Size(found->mesh)) {
        spdlog::info("team control arms: {} missing, showing the player's hands", found->mesh);
        return nullptr;
    }
    return forms::LookupForm<RE::TESObjectARMO>(found->armor, "B21_Teams.esp");
}

std::vector<Held> HandWear(RE::Actor& actor)
{
    std::vector<Held> worn;
    if (!actor.inventoryList) return worn;
    RE::BSAutoReadLock lock{actor.inventoryList->rwLock};
    for (auto& item : actor.inventoryList->data) {
        auto* armor = item.object ? item.object->As<RE::TESObjectARMO>() : nullptr;
        if (!armor || !(armor->bipedModelData.bipedObjectSlots & kHands)) continue;
        std::uint32_t index{};
        for (auto* entry = item.stackData.get(); entry; entry = entry->nextStack.get(), ++index)
            if (entry->IsEquipped()) worn.push_back({armor, RE::BSTSmartPointer<RE::TBO_InstanceData>{item.GetInstanceData(index)}});
    }
    return worn;
}

std::optional<Held> Wielded(RE::Actor& actor)
{
    auto* data = actor.currentProcess ? actor.currentProcess->middleHigh : nullptr;
    if (!data) return std::nullopt;
    RE::BSAutoLock<RE::BSSpinLock> lock{data->equippedItemsLock};
    for (auto& equipped : data->equippedItems) {
        auto* object = equipped.item.object ? equipped.item.object->As<RE::TESBoundObject>() : nullptr;
        if (object && object->IsWeapon()) return Held{object, equipped.item.instanceData};
    }
    return std::nullopt;
}

// Without an instance any stack of the object will do. Resolve the stack, then equip outside the inventory lock.
bool Equip(RE::Actor& actor, const Held& held, bool wear)
{
    auto* manager = RE::ActorEquipManager::GetSingleton();
    if (!manager || !actor.inventoryList) return false;
    std::optional<std::uint32_t> stack;
    RE::BSTSmartPointer<RE::TBO_InstanceData> instance;
    {
        RE::BSAutoReadLock lock{actor.inventoryList->rwLock};
        for (auto& item : actor.inventoryList->data) {
            if (item.object != held.object) continue;
            std::uint32_t index{};
            for (auto* entry = item.stackData.get(); entry && !stack; entry = entry->nextStack.get(), ++index) {
                auto* data = item.GetInstanceData(index);
                if (!entry->count || (held.instance && data != held.instance.get())) continue;
                stack = index;
                instance.reset(data);
            }
            break;
        }
    }
    if (!stack) return false;
    const RE::BGSObjectInstance selected{held.object, instance.get()};
    return wear ? manager->EquipObject(&actor, selected, *stack, 1, nullptr, false, false, false, true, false)
                : manager->UnequipObject(&actor, &selected, 1, nullptr, *stack, false, false, false, true, nullptr);
}

void Release(RE::PlayerCharacter& player, RE::TESBoundObject* copy)
{
    if (!copy) return;
    const Quiet quiet{true, true};
    Equip(player, {copy, nullptr}, false);
    RE::TESObjectREFR::RemoveItemData remove{copy, 1};
    player.RemoveItem(remove);
}

void ReleaseCopy(RE::PlayerCharacter& player)
{
    Release(player, std::exchange(arms.copy, nullptr));
}

Vector From(const RE::NiPoint3& point)
{
    return {point.x, point.y, point.z};
}

Rows From(const RE::NiMatrix3& matrix)
{
    Rows rows;
    for (std::size_t i = 0; i < 3; ++i) rows[i] = {matrix.entry[i].x, matrix.entry[i].y, matrix.entry[i].z};
    return rows;
}

constexpr bool Raised(RE::WEAPON_STATE state)
{
    using enum RE::WEAPON_STATE;
    return state == kWantToDraw || state == kDrawing || state == kDrawn;
}

constexpr bool Settled(RE::WEAPON_STATE state)
{
    return state == RE::WEAPON_STATE::kSheathed || state == RE::WEAPON_STATE::kDrawn;
}

// Only one of the player's two animation graphs runs. The chase camera state leaves the first-person one frozen, so
// this is the engine's own switch to it; the player's world body is hidden meanwhile.
void AnimateArms(RE::PlayerCharacter& player, bool on)
{
    static REL::Relocation<void(RE::PlayerCharacter*, bool)> show{ids::Control::Show1stPerson};
    show(&player, on);
}

void Play(RE::PlayerCharacter& player, const char* event)
{
    const bool accepted = player.NotifyAnimationGraphImpl(event);
    // TEMP arms animation probe: remove once firing and reloading are confirmed in game.
    spdlog::info("arms animation probe: {} accepted {}", event, accepted);
}

using WeaponFireFn = bool (*)(void*, RE::Actor*, const RE::BSFixedString&);
WeaponFireFn originalWeaponFire{};
std::atomic_bool memberFired{};

bool WeaponFire(void* handler, RE::Actor* actor, const RE::BSFixedString& payload)
{
    if (Active()) {
        // The arms only act out the member's shot; it must not fire the player's weapon too.
        if (actor == RE::PlayerCharacter::GetSingleton()) return true;
        if (actor == Actor().get()) memberFired = true;
    }
    return originalWeaponFire(handler, actor, payload);
}
}

bool InstallArms()
{
    return fusionframework::hooks::Install({ids::Control::WeaponFire, reinterpret_cast<void*>(&WeaponFire),
                                               reinterpret_cast<void**>(&originalWeaponFire)},
        "team control arms");
}

void MirrorWeapon(RE::Actor& member)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player) return;
    const Quiet quiet{true, true};
    if (!arms.shown) {
        arms.shown = true;
        memberFired = false;
        arms.own = Wielded(*player);
        arms.drawn = Raised(player->weaponState);
        auto* root = player->Get3D(true);
        arms.culled = !root || root->GetAppCulled();
        // AI drivers holster an idle weapon; keep the player's raised while it mirrors the member's.
        if (auto* high = player->currentProcess ? player->currentProcess->high : nullptr) {
            arms.alert = high->weaponAlertDrawn;
            high->weaponAlertDrawn = true;
        }
        if (auto* sleeves = SleevesFor(member); sleeves && !player->GetInventoryObjectCount(sleeves)) {
            arms.gloves = HandWear(*player);
            player->AddObjectToContainer(sleeves, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
            arms.sleeves = sleeves;
            const bool worn = Equip(*player, {sleeves, nullptr}, true);
            spdlog::info("team control arms: synth arms {:08X} worn {}, displaced {} hand items", sleeves->GetFormID(), worn,
                arms.gloves.size());
        }
    }
    const auto wielded = Wielded(member);
    auto* object = wielded ? wielded->object : nullptr;
    if (object != arms.mirrored) {
        arms.mirrored = object;
        ReleaseCopy(*player);
        bool equipped{};
        if (object) {
            // The player gets a plain copy only when they own none, so removing one later takes nothing of theirs.
            if (!player->GetInventoryObjectCount(object)) {
                player->AddObjectToContainer(object, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                arms.copy = object;
            }
            equipped = Equip(*player, {object, nullptr}, true);
        }
        spdlog::info("team control arms: mirroring {:08X}, copy {}, equipped {}", object ? object->GetFormID() : 0,
            arms.copy != nullptr, equipped);
    }
    const bool raised = Raised(member.weaponState);
    if (Settled(player->weaponState) && Raised(player->weaponState) != raised) player->DrawWeaponMagicHands(raised);
    static REL::Relocation<bool(const RE::PlayerCharacter*)> thirdPerson{ids::Control::Is3rdPersonVisible};
    if (thirdPerson(player)) return AnimateArms(*player, true);
    const bool reloading = member.gunState == RE::GUN_STATE::kReloading;
    if (reloading && !arms.reloading) Play(*player, "reloadStart");
    arms.reloading = reloading;
    if (memberFired.exchange(false)) Play(*player, "attackStart");
}

void PlaceArms(const RE::NiAVObject& camera)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    auto* playerCamera = RE::PlayerCamera::GetSingleton();
    if (!arms.shown || !player || !playerCamera) return;
    auto* root = player->Get3D(true);
    static const RE::BSFixedString name("Camera");
    auto* bone = root ? root->GetObjectByName(name) : nullptr;
    const auto& first = playerCamera->cameraStates[RE::CameraState::kFirstPerson];
    if (!bone || !first) return;
    // DrawWorld draws first-person 3D from the first-person state's translation with the world camera's turn
    // (DrawWorld::Move1stPersonToOrigin), so the rig turns with our view and its camera bone goes there.
    RE::NiPoint3 origin;
    first->GetTranslation(origin);
    if (root->GetAppCulled()) root->SetAppCulled(false);
    auto placed = PlaceRig({From(root->world.rotate), From(root->world.translate)}, From(bone->world.translate),
        From(camera.world.rotate), From(origin));
    if (const auto* parent = root->parent) placed = UnderParent({From(parent->world.rotate), From(parent->world.translate)}, placed);
    for (std::size_t i = 0; i < 3; ++i) {
        auto& row = root->local.rotate.entry[i];
        row.x = placed.rotate[i][0];
        row.y = placed.rotate[i][1];
        row.z = placed.rotate[i][2];
    }
    root->local.translate = {placed.translate[0], placed.translate[1], placed.translate[2]};
    RE::NiUpdateData update{};
    root->Update(update);
    // TEMP arms probe: remove once the rig's placement and animation are confirmed in game.
    static std::chrono::steady_clock::time_point last;
    if (const auto now = std::chrono::steady_clock::now(); now - last >= std::chrono::seconds(1)) {
        last = now;
        const auto& bend = bone->local.rotate.entry;
        const auto miss = bone->world.translate - origin;
        const auto& turned = root->world.rotate.entry;
        const auto& view = camera.world.rotate.entry;
        spdlog::info("arms probe: origin ({:.0f} {:.0f} {:.0f}) bone ({:.0f} {:.0f} {:.0f}) miss {:.1f} parent {} bone local "
                     "({:.1f} {:.1f} {:.1f}) rotate row1 ({:.2f} {:.2f} {:.2f}) root world row1 ({:.2f} {:.2f} {:.2f}) view row1 "
                     "({:.2f} {:.2f} {:.2f}) weapon state {}",
            origin.x, origin.y, origin.z, bone->world.translate.x, bone->world.translate.y, bone->world.translate.z,
            std::sqrt(miss.Dot(miss)), root->parent != nullptr, bone->local.translate.x, bone->local.translate.y,
            bone->local.translate.z, bend[1].x, bend[1].y, bend[1].z, turned[1].x, turned[1].y, turned[1].z, view[1].x,
            view[1].y, view[1].z, static_cast<int>(player->weaponState));
    }
}

void HideArms()
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!arms.shown || !player) {
        arms = {};
        return;
    }
    AnimateArms(*player, false);
    ReleaseCopy(*player);
    Release(*player, std::exchange(arms.sleeves, nullptr));
    for (const auto& glove : arms.gloves) Equip(*player, glove, true);
    if (arms.own) Equip(*player, *arms.own, true);
    if (Raised(player->weaponState) != arms.drawn) player->DrawWeaponMagicHands(arms.drawn);
    if (auto* high = player->currentProcess ? player->currentProcess->high : nullptr) high->weaponAlertDrawn = arms.alert;
    if (auto* root = player->Get3D(true); root && root->GetAppCulled() != arms.culled) root->SetAppCulled(arms.culled);
    spdlog::info("team control arms: restored, own weapon {:08X}", arms.own ? arms.own->object->GetFormID() : 0);
    arms = {};
}
}
