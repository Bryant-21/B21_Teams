#include "pch.h"
#include "TeamOrders.h"
#include "Affinity.h"
#include "Api.h"
#include "CompanionTeam.h"
#include "Control.h"
#include "FormationRules.h"
#include "OrderView.h"
#include "Outfits.h"
#include "OutsideFollowerRules.h"
#include "OutsideFollowers.h"
#include "Parked.h"
#include "Revive.h"
#include "Settings.h"
#include "TeamOptions.h"
#include "TeamRoster.h"
#include "UiText.h"
#include "VehicleOrders.h"
#include "fusionframework/Api.h"
#include "fusionframework/contracts/FusionHUDLooks.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Tasks.h"

#include <atomic>
#include <mutex>

namespace b21teams::orders {
namespace {
using namespace companionteam;
using ID = std::uint32_t;
enum Action { Command = 10, Trade, Lead, Home, Driver, Help, EnterFrame, Submenu, TakeControl, Appearance, Wear = 20,
    SetFormation = 30, HomeTo = 40, AffinityTo = 50, Affinity = 60, Recruit = 70, Find = 80 };
static_assert(Command == int{outside::Command} && Trade == int{outside::Trade} && Home == int{outside::Home} &&
              B21Teams_Attack == int{outside::Attack} && B21Teams_ExitArmor == int{outside::ExitArmor});
// B21_Teams_TeamScript.SendHomeTo's choices.
constexpr int OwnHome = 0, Settlement = 1, HereSettlement = 2;

struct Choice {
    int action{};
    ID member{}, target{};
};

struct Page {
    OrderView view;
    std::vector<Choice> choices;

    void Add(std::string label, int action, ID member = 0, ID target = 0)
    {
        view.items.push_back({std::move(label)});
        choices.push_back({action, member, target});
    }
};

std::atomic_uint64_t generation{};
bool registered{};

const FusionHUDLooks_Api* Looks()
{
    const auto* looks = fusionframework::api::Find<FusionHUDLooks_Api>(kFusionHUDLooksApi);
    return FUSIONFRAMEWORK_API_HAS(looks, edit) ? looks : nullptr;
}

void Execute(Choice choice)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    auto* target = RE::TESForm::GetFormByID<RE::TESObjectREFR>(choice.target);
    if (!player || player->IsDead(false)) return;
    const int action = choice.action;
    if (action == Affinity) return;
    if (action == Find) {
        parked::ToggleFind();
        return;
    }
    if (action == Recruit) {
        if (auto* actor = target ? target->As<RE::Actor>() : nullptr) Dispatch("RecruitSettler", actor);
        return;
    }
    if (action >= AffinityTo) {
        // AffinityTo: the team default; then one per mode.
        affinity::Choose(choice.member, action == AffinityTo ? std::nullopt :
            std::optional{static_cast<affinity::Mode>(action - AffinityTo - 1)});
        return;
    }
    if (action >= HomeTo) {
        if (auto* actor = RE::TESForm::GetFormByID<RE::Actor>(choice.member))
            Dispatch("SendHomeTo", actor, nullptr, action - HomeTo);
        return;
    }
    if (action >= SetFormation) {
        const auto index = static_cast<std::size_t>(action - SetFormation);
        if (index < formation::kValues.size()) {
            settings::Store().Update([index](fusionframework::config::Document& doc) {
                doc.Set("Companions", "sFormation", formation::kValues[index]);
            });
        }
        return;
    }
    if (action == B21Teams_Attack) {
        auto* victim = target ? target->As<RE::Actor>() : nullptr;
        if (!victim || victim->IsDead(true) || !victim->GetHostileToActor(player) || team::IsMember(choice.target)) {
            Notice("$B21_Teams_TargetLost", 0);
            return;
        }
    }
    if (action == B21Teams_Stop) Dispatch("StopFighting");
    const bool armor = action == B21Teams_EnterArmor || action == B21Teams_ExitArmor;
    if (armor && !choice.member) Dispatch("ArmorOrder", player, nullptr, action);
    for (const auto& member : team::Members()) {
        if (choice.member && member.formID != choice.member) continue;
        auto* actor = RE::TESForm::GetFormByID<RE::Actor>(member.formID);
        if (!actor || actor->IsDead(true) || actor->IsDisabled() || actor->GetCurrentScene()) continue;
        if (member.role == Role::Parallel) {
            if (outside::Takes(action, choice.member != 0) && outside::Runs(*actor))
                Dispatch("OutsideOrder", actor, target ? target : player, action);
            continue;
        }
        if (const auto reply = ReplyFromVehicle(vehicleorders::Ordered(member.formID), action == B21Teams_Follow, action == B21Teams_Wait, choice.member != 0);
            reply != VehicleReply::Usual) {
            if (reply == VehicleReply::Leave) Dispatch("LeaveVehicle", actor, nullptr, action);
            continue;
        }
        if (action != Driver && InVehicle(*actor)) continue;
        if (api::Owns(actor)) {
            if (!choice.member && action <= B21Teams_ExitArmor) api::Order(actor, action, target);
            continue;
        }
        if (action == Help) {
            if (revive::CanHelp(*actor)) Dispatch("HelpUp", actor);
            return;
        }
        if (revive::Downed(*actor)) continue;
        if (action == TakeControl && choice.member) {
            control::AfterMenu(*actor);
            return;
        }
        if (action == Appearance && choice.member) {
            if (const auto* looks = Looks()) looks->edit(actor);
            return;
        }
        if (action == B21Teams_Follow || action == B21Teams_Wait ||
            ((action == B21Teams_Attack || action == B21Teams_Come) && member.role == Role::Light)) {
            Dispatch("MemberOrder", actor, target ? target : player, action);
        } else if (action == B21Teams_CombatClothes || action == B21Teams_TownClothes) {
            outfits::Order(*actor, action - B21Teams_CombatClothes, true);
        } else if (action >= Wear) {
            outfits::Order(*actor, action - Wear);
        } else if (choice.member && (member.role == Role::Light || member.role == Role::Lead)) {
            switch (action) {
            case Command: Dispatch("CommandMember", actor); break;
            case Trade: Dispatch("TradeMember", actor); break;
            case Lead: Dispatch("MakeLead", actor); break;
            case Home: Dispatch("SendHome", actor); break;
            case Driver: Dispatch("ToggleDriver", actor); break;
            case EnterFrame:
                if (target) Dispatch(vehicleorders::Offered(target) ? "OrderVehicle" : "EnterFrame", actor, target);
                else Notice("$B21_Teams_ArmorUnavailable", 0);
                break;
            default:
                if (armor) Dispatch("ArmorOrder", actor, nullptr, action);
                break;
            }
        }
    }
}

class Menu final : public fusionui::Client {
public:
    void Show(Page main, Page subpage, Page home = {}, Page affinity = {})
    {
        if (fusionui::IsOpen(*this)) return;
        {
            std::lock_guard lock(mutex_);
            main_ = std::move(main);
            subpage_ = std::move(subpage);
            home_ = std::move(home);
            affinity_ = std::move(affinity);
            inSubpage_ = false;
        }
        fusionui::Open(*this);
    }

    void OnContextCreated(const fusionui::FrameContext&) override { fusionui::fo4::InitContext(); }
    bool PrepareAppearance() override
    {
        ApplyStyle();
        return false;
    }
    void Draw(const fusionui::FrameContext& frame) override
    {
        if (!frame.focused) return;
        std::optional<Choice> choice;
        const auto epoch = generation.load();
        {
            std::lock_guard lock(mutex_);
            auto& page = inSubpage_ ? subpage_ : main_;
            const int clicked = page.view.Draw();
            if (clicked == -1) return;
            if (clicked < 0 && inSubpage_) {
                inSubpage_ = false;
                main_.view.armed = false;
                return;
            }
            if (clicked >= 0) choice = page.choices[clicked];
            if (choice && choice->action == Home && !home_.choices.empty()) {
                main_ = std::move(home_);
                home_ = {};
                inSubpage_ = false;
                return;
            }
            if (choice && choice->action == Affinity && !affinity_.choices.empty()) {
                main_ = std::move(affinity_);
                affinity_ = {};
                inSubpage_ = false;
                return;
            }
            if (choice && choice->action == Submenu) {
                inSubpage_ = true;
                subpage_.view.armed = false;
                return;
            }
        }
        fusionui::Close(*this);
        if (choice) fusionui::QueueGameTask([epoch, chosen = *choice] {
            if (generation == epoch) Execute(chosen);
        });
    }

private:
    std::mutex mutex_;
    Page main_, subpage_, home_, affinity_;
    bool inSubpage_{};
} menu;

std::string ActorName(RE::Actor& actor, std::string_view fallback = "Companion")
{
    const auto* name = actor.GetDisplayFullName();
    return name && *name ? std::string(name) : i18n::Text(fallback);
}

void Group(Page& page, Page& formations, RE::Actor* target, const TeamOptions& options)
{
    page.view.title = i18n::Text("Team orders");
    page.view.heading = i18n::Text("Team");
    // OrdersAt passes a settler under the crosshair as the target too.
    const bool recruit = target && Recruitable(*target);
    if (recruit) page.Add(i18n::Format("Recruit {}", ActorName(*target, "Settler")), Recruit, 0, target->GetFormID());
    page.Add(i18n::Text("Everyone follow"), B21Teams_Follow);
    page.Add(i18n::Text("Everyone wait here"), B21Teams_Wait);
    page.Add(i18n::Text("Come to me"), B21Teams_Come);
    if (target && !recruit) {
        page.Add(i18n::Text("Attack my target"), B21Teams_Attack, 0, target->GetFormID());
        page.view.lines.emplace_back(i18n::Text("Target"), ActorName(*target, "Target"));
    }
    page.Add(i18n::Text("Stop fighting"), B21Teams_Stop);
    formations.view.title = i18n::Text("Formation");
    formations.view.heading = page.view.heading;
    page.Add(formations.view.title, Submenu);
    formations.view.list.SetCount(static_cast<int>(formation::kValues.size()));
    for (std::size_t i = 0; i < formation::kValues.size(); ++i) {
        formations.Add(i18n::Text(formation::kLabels[i]), SetFormation + static_cast<int>(i));
        if (options.formation == formation::kValues[i]) {
            formations.view.list.Select(static_cast<int>(i));
            formations.view.items.back().equipped = true;
            page.view.lines.emplace_back(formations.view.title, formations.view.items.back().name);
        }
    }
    formations.view.lines.emplace_back(i18n::Text("Arrange light members outdoors. Follow distance controls spacing."), "");
    if (options.memberOutfits) {
        page.Add(i18n::Text("Gear up"), B21Teams_CombatClothes);
        page.Add(i18n::Text("Town clothes"), B21Teams_TownClothes);
    }
    if (options.powerArmorOrders) {
        page.Add(i18n::Text("Enter power armor"), B21Teams_EnterArmor);
        page.Add(i18n::Text("Exit power armor"), B21Teams_ExitArmor);
    }
    if (parked::Finding()) page.Add(i18n::Text("Stop finding team members"), Find);
    else if (parked::AnyToFind()) page.Add(i18n::Text("Find team members"), Find);
    int following{}, waiting{}, down{};
    for (const auto& member : team::Members()) {
        auto* actor = RE::TESForm::GetFormByID<RE::Actor>(member.formID);
        if (!actor || (member.role == Role::Parallel && !outside::Runs(*actor))) continue;
        if (revive::Downed(*actor)) ++down;
        else if (Holding(*actor, member.role)) ++waiting;
        else ++following;
    }
    page.view.lines.emplace_back(i18n::Text("Following"), std::to_string(following));
    page.view.lines.emplace_back(i18n::Text("Waiting"), std::to_string(waiting));
    page.view.lines.emplace_back(i18n::Text("Downed"), std::to_string(down));
    page.view.lines.emplace_back(i18n::Text("Aim at a member"), i18n::Text("Individual orders"));
    if (options.powerArmorOrders) page.view.lines.emplace_back(i18n::Text("Aim at a frame"), i18n::Text("Choose a member"));
    if (vehicleorders::Available()) page.view.lines.emplace_back(i18n::Text("Aim at a vehicle"), i18n::Text("Choose a member"));
}

void HomePicker(Page& page, RE::Actor& who)
{
    const auto id = who.GetFormID();
    page.view.title = i18n::Text("Send home");
    page.view.heading = ActorName(who);
    page.Add(i18n::Text("Choose a settlement"), HomeTo + Settlement, id);
    page.Add(i18n::Text("Their own home"), HomeTo + OwnHome, id);
    page.Add(i18n::Text("This settlement"), HomeTo + HereSettlement, id);
    page.view.lines.emplace_back(i18n::Text("This settlement: the one of yours you are standing in."), "");
}

void AffinityPicker(Page& page, RE::Actor& who)
{
    const auto id = who.GetFormID();
    const auto own = affinity::Own(id);
    page.view.title = i18n::Text("Affinity");
    page.view.heading = ActorName(who);
    page.view.list.SetCount(static_cast<int>(affinity::kLabels.size()) + 1);
    page.Add(i18n::Format("Team default ({})", i18n::Text(affinity::kLabels[std::to_underlying(affinity::TeamDefault())])),
        AffinityTo, id);
    for (std::size_t i = 0; i < affinity::kLabels.size(); ++i)
        page.Add(i18n::Text(affinity::kLabels[i]), AffinityTo + 1 + static_cast<int>(i), id);
    const int current = own ? std::to_underlying(*own) + 1 : 0;
    page.view.list.Select(current);
    page.view.items[current].equipped = true;
    page.view.lines.emplace_back(i18n::Text("How what you do changes their affinity."), "");
    page.view.lines.emplace_back(i18n::Text("Off"), i18n::Text("No change"));
    page.view.lines.emplace_back(i18n::Text("Likes only"), i18n::Text("Dislikes ignored"));
    page.view.lines.emplace_back(i18n::Text("Flipped"), i18n::Text("Likes and dislikes swap"));
    page.view.lines.emplace_back(i18n::Text("Affinity they have stays."), "");
}

void Individual(Page& page, Page& clothes, Page& home, Page& feelings, RE::Actor& who, Role role, const TeamOptions& options)
{
    const auto id = who.GetFormID();
    page.view.title = i18n::Text("Team");
    page.view.heading = ActorName(who);
    page.view.lines = memberstatus::Snapshot(who);
    if (revive::CanHelp(who)) page.Add(i18n::Text("Help up"), Help, id);
    if (revive::Downed(who) || who.GetCurrentScene()) return;
    const bool waiting = Holding(who, role);
    const bool light = role == Role::Light;
    const bool orderable = light || role == Role::Lead;
    const bool seated = InVehicle(who);
    const bool driving = DriveState(who) != 0;
    if (orderable && !seated) page.Add(i18n::Text("Command"), Command, id);
    const bool ordered = vehicleorders::Ordered(id);
    if (ordered) {
        page.Add(i18n::Text("Follow me on foot"), B21Teams_Follow, id);
        if (seated) page.Add(i18n::Text("Wait here"), B21Teams_Wait, id);
    } else if (orderable && !waiting && RE::TESDataHandler::GetSingleton()->LookupModByName("B21_Vehicles.esp"))
        page.Add(driving ? i18n::Text("Stop driving") : i18n::Text("Follow me in a vehicle"), Driver, id);
    if (seated) return;
    if (options.betaTeamControl && orderable && !driving && who.DoGetSitSleepState() == RE::SIT_SLEEP_STATE::kNormal &&
        !who.IsDead(true) && !who.IsDisabled())
        page.Add(i18n::Text("Take control"), TakeControl, id);
    if (orderable)
        if (const auto* looks = Looks(); looks && looks->canEdit(&who)) page.Add(i18n::Text("Edit appearance"), Appearance, id);
    page.Add(waiting ? i18n::Text("Follow me") : i18n::Text("Wait here"), waiting ? B21Teams_Follow : B21Teams_Wait, id);
    if (orderable) page.Add(i18n::Text("Carry equipment"), Trade, id);
    if (options.memberOutfits && role != Role::Dogmeat) {
        page.Add(i18n::Text("Outfits"), Submenu, id);
        clothes.view.title = i18n::Text("Outfits");
        clothes.view.heading = page.view.heading;
        clothes.view.lines = page.view.lines;
        clothes.Add(i18n::Text("Wear combat outfit"), Wear, id);
        clothes.Add(i18n::Text("Wear town outfit"), Wear + 1, id);
        clothes.Add(i18n::Text("Wear home outfit"), Wear + 2, id);
        clothes.Add(i18n::Text("Save current as combat"), Wear + 3, id);
        clothes.Add(i18n::Text("Save current as town"), Wear + 4, id);
        clothes.Add(i18n::Text("Save current as home"), Wear + 5, id);
        clothes.Add(outfits::HideHelmet(who) ? i18n::Text("Show helmet outside combat") :
            i18n::Text("Hide helmet outside combat"), Wear + 6, id);
    }
    if (orderable && BoundScript(who, "CompanionActorScript")) {
        page.Add(i18n::Text("Affinity"), Affinity, id);
        AffinityPicker(feelings, who);
    }
    if (!orderable) return;
    if (options.powerArmorOrders) {
        const bool inside = RE::PowerArmor::ActorInPowerArmor(who);
        page.Add(inside ? i18n::Text("Exit power armor") : i18n::Text("Enter power armor"),
                 inside ? B21Teams_ExitArmor : B21Teams_EnterArmor, id);
    }
    if (light && BoundScript(who, "CompanionActorScript")) page.Add(i18n::Text("Lead the team"), Lead, id);
    page.Add(i18n::Text("Send home"), Home, id);
    // The lead leaves through the game's own dismissal, which has its own settlement list.
    if (light && options.sendHomeChoice) HomePicker(home, who);
}

// The page of a follower another mod runs: only what that mod's own talk and commands do.
void Outside(Page& page, RE::Actor& who, const TeamOptions& options)
{
    const auto id = who.GetFormID();
    page.view.title = i18n::Text("Team");
    page.view.heading = ActorName(who);
    page.view.lines = memberstatus::Snapshot(who);
    // That mod keeps its own affinity, which we don't read.
    std::erase_if(page.view.lines, [label = i18n::Text("Affinity")](const auto& line) { return line.first == label; });
    if (revive::Downed(who) || who.GetCurrentScene() || InVehicle(who)) return;
    const bool waiting = outside::Waiting(who);
    page.Add(i18n::Text("Command"), Command, id);
    page.Add(waiting ? i18n::Text("Follow me") : i18n::Text("Wait here"), waiting ? B21Teams_Follow : B21Teams_Wait, id);
    page.Add(i18n::Text("Carry equipment"), Trade, id);
    if (options.powerArmorOrders && RE::PowerArmor::ActorInPowerArmor(who))
        page.Add(i18n::Text("Exit power armor"), B21Teams_ExitArmor, id);
    page.Add(i18n::Text("Send home"), Home, id);
}

bool OpenOrders(std::monostate, RE::Actor* who, RE::Actor* enemy, RE::TESObjectREFR* frame, std::vector<RE::TESObjectREFR*> pilots)
{
    if (!registered) return false;
    const auto epoch = generation.load();
    std::vector<ID> ids;
    for (auto* pilot : pilots) if (pilot) ids.push_back(pilot->GetFormID());
    F4SE::GetTaskInterface()->AddTask([epoch, ids = std::move(ids), actorID = who ? who->GetFormID() : 0,
        target = enemy ? enemy->GetFormID() : 0, frameID = frame ? frame->GetFormID() : 0] {
        if (generation != epoch) return;
        Page page, subpage, home, feelings;
        const auto options = Options();
        if (actorID) {
            const auto roster = team::Members();
            const auto found = std::ranges::find(roster, actorID, &team::Member::formID);
            auto* actor = RE::TESForm::GetFormByID<RE::Actor>(actorID);
            const bool outsider = actor && outside::Runs(*actor);
            if (!actor || found == roster.end() || (found->role == Role::Parallel && !outsider) || api::Owns(actor)) {
                Notice("$B21_Teams_OwnSystem", actorID);
                return;
            }
            if (outsider) Outside(page, *actor, options);
            else Individual(page, subpage, home, feelings, *actor, found->role, options);
        } else if (frameID) {
            const bool vehicle = vehicleorders::Offered(RE::TESForm::GetFormByID<RE::TESObjectREFR>(frameID));
            page.view.title = vehicle ? i18n::Text("Get in") : i18n::Text("Enter power armor");
            page.view.heading = vehicle ? i18n::Text("Vehicle") : i18n::Text("Power armor");
            page.view.lines.emplace_back(vehicle ? i18n::Text("Choose a member for the targeted vehicle.") :
                i18n::Text("Choose a member for the targeted frame."), "");
            for (const auto id : ids)
                if (auto* actor = RE::TESForm::GetFormByID<RE::Actor>(id))
                    page.Add(ActorName(*actor), EnterFrame, id, frameID);
        } else {
            Group(page, subpage, RE::TESForm::GetFormByID<RE::Actor>(target), options);
        }
        if (page.choices.empty()) Notice("$B21_Teams_Busy", actorID);
        else menu.Show(std::move(page), std::move(subpage), std::move(home), std::move(feelings));
    });
    return true;
}
}

void Bind(RE::BSScript::IVirtualMachine* vm)
{
    vm->BindNativeMethod("B21:B21_Teams_Native", "OpenOrders", OpenOrders, false);
}

void Install()
{
    registered = fusionui::Register(menu, {.name = "B21_TeamsOrders", .modal = true, .pausesGame = true});
}

void SyncArmor(bool enter)
{
    const int action = enter ? B21Teams_EnterArmor : B21Teams_ExitArmor;
    for (const auto& member : team::Members())
        if (auto* actor = RE::TESForm::GetFormByID<RE::Actor>(member.formID); actor && member.role != Role::Parallel && api::Owns(actor))
            api::Order(actor, action, nullptr);
    Dispatch("SyncArmor", nullptr, nullptr, action);
}

void Clear()
{
    ++generation;
    if (registered && fusionui::IsOpen(menu)) fusionui::Close(menu);
}
}
