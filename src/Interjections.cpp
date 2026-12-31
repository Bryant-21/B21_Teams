#include "pch.h"
#include "Interjections.h"
#include "InterjectionLine.h"
#include "InterjectionRules.h"
#include "InterjectionSource.h"
#include "Api.h"
#include "CompanionTeam.h"
#include "Control.h"
#include "GameIDs.h"
#include "Revive.h"
#include "TeamOptions.h"
#include "TeamRoster.h"
#include "fusionframework/PlayerUpdate.h"

#include <atomic>
#include <deque>
#include <utility>

namespace b21teams::interjections {
namespace {
using companionteam::Role;
struct Exchange {
    // Quest dialogue forms unload when the quest stops, even between two responses.
    RE::TESFormID topic{}, scene{}, playerScene{};
    std::deque<RE::TESFormID> remaining;
    Timing timing;
} current;
std::atomic_uint64_t speaking{};
bool listening{};
float elapsed{};

std::uint64_t Speech(RE::TESFormID actor, RE::TESFormID info)
{
    return (static_cast<std::uint64_t>(actor) << 32) | info;
}

bool Available(RE::Actor& actor, RE::PlayerCharacter& player)
{
    static auto* distance = forms::LookupForm<RE::TESGlobal>(0x16650C, "Fallout4.esm");
    const auto* here = player.GetParentCell();
    const auto* there = actor.GetParentCell();
    const auto d = actor.GetPosition() - player.GetPosition();
    return distance && distance->value > 0 && d.Dot(d) < distance->value * distance->value &&
        here && there && (here == there || (!here->IsInterior() && !there->IsInterior() && here->worldSpace &&
        here->worldSpace == there->worldSpace)) && actor.currentProcess && actor.currentProcess->high &&
        actor.Get3D() && !actor.IsDead(true) && !actor.IsDisabled() && !actor.IsDeleted() &&
        !actor.GetCurrentScene() && !actor.IsInCombat() && !revive::Downed(actor) && !api::Owns(&actor) &&
        !companionteam::Holding(actor, Role::Light) && !companionteam::InVehicle(actor) && !companionteam::DriveState(actor);
}

bool Talking(RE::PlayerCharacter& player, RE::BGSScene& scene)
{
    if (player.IsTalking()) return true;
    if (auto* menu = RE::MenuTopicManager::GetSingleton(); menu && menu->menuOpen) {
        if (const auto ref = menu->speaker.get(); ref && ref->IsTalking()) return true;
    }
    if (scene.parentQuest)
        for (auto alias : scene.actors)
            if (const auto ref = scene.parentQuest->GetAliasedRef(alias).get(); ref && ref->IsTalking()) return true;
    for (const auto& member : team::Members())
        if (auto* who = RE::TESForm::GetFormByID<RE::Actor>(member.formID); who && who->IsTalking()) return true;
    return false;
}

void Next(RE::PlayerCharacter& player, RE::TESTopic& topic)
{
    const auto fills = team::LightFills();
    while (!current.remaining.empty()) {
        const auto id = current.remaining.front();
        current.remaining.pop_front();
        auto* actor = RE::TESForm::GetFormByID<RE::Actor>(id);
        if (!actor || !std::ranges::contains(fills, id) || !team::IsMember(id) || !Available(*actor, player) ||
            actor->IsTalking()) continue;
        auto* info = PickLine(topic, *actor, player);
        if (!info) continue;
        static REL::Relocation<void(RE::TESObjectREFR*, RE::TESTopic*, RE::TESTopicInfo*, RE::Actor*,
            RE::TESObjectREFR*, bool)> say{ids::Interjection::SayTopic};
        current.timing = {};
        speaking = Speech(id, info->GetFormID());
        spdlog::debug("companion comment: {:08X} topic {:08X} info {:08X}", id, current.topic, info->GetFormID());
        say(actor, &topic, info, nullptr, &player, false);
        return;
    }
}

void Update(RE::PlayerCharacter* player, float delta)
{
    if (!std::isfinite(delta) || delta <= 0 || delta > 1) return;
    elapsed += delta;
    if (elapsed < 0.1F) return;
    const auto dt = std::exchange(elapsed, 0.0F);
    if (!player || !player->GetParentCell() || !team::HasMembers() || !companionteam::Enabled() ||
        !companionteam::Options().companionInterjections || control::Active() || player->IsDead(true) ||
        player->IsInCombat() || companionteam::InVehicle(*player)) {
        if (listening) Reset();
        return;
    }
    if (const auto* main = RE::Main::GetSingleton(); main && (!main->gameActive || main->freezeTime)) return;
    listening = true;
    PollSource(*player);
    if (current.remaining.empty()) return;
    auto* scene = RE::TESForm::GetFormByID<RE::BGSScene>(current.scene);
    auto* topic = RE::TESForm::GetFormByID<RE::TESTopic>(current.topic);
    auto* active = player->GetCurrentScene();
    if (!scene || !topic || (active && scene != active && active->GetFormID() != current.playerScene)) {
        current = {};
        return;
    }
    const auto step = current.timing.Advance(dt, speaking != 0, Talking(*player, *scene));
    if (step == Step::Speak) Next(*player, *topic);
    else if (step == Step::Discard) current = {};
}
}

void NotifySpeech(const RE::TESTopicInfoEvent& event)
{
    if (event.speakerRef && event.eventType == RE::TESTopicInfoEvent::EventType::kEnd) {
        auto expected = Speech(event.speakerRef->GetFormID(), event.topicInfoFormID);
        speaking.compare_exchange_strong(expected, 0);
    }
}

void QueueTopic(RE::TESTopic& topic, RE::BGSScene* scene, RE::Actor* speaker)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!listening || !player || !scene || !CompanionTopic(topic)) return;
    // A new dialogue choice supersedes any unsaid responses to the last one.
    auto* active = player->GetCurrentScene();
    current = {topic.GetFormID(), scene->GetFormID(), active ? active->GetFormID() : 0};
    for (const auto& member : team::Members()) {
        if (member.role != Role::Light) continue;
        auto* who = RE::TESForm::GetFormByID<RE::Actor>(member.formID);
        // A recruited settler has no companion lines.
        if (who && who != speaker && Available(*who, *player) && companionteam::BoundScript(*who, "CompanionActorScript"))
            current.remaining.push_back(member.formID);
    }
}

void Reset()
{
    ResetSource();
    listening = false;
    current = {};
    speaking = 0;
    elapsed = 0;
}

void Install()
{
    InstallSource();
    fusionframework::player::OnUpdate(510, Update);
}
}
