#include "pch.h"
#include "InterjectionSource.h"
#include "InterjectionLine.h"
#include "Interjections.h"
#include "Api.h"
#include "CompanionTeam.h"

#include <array>
#include <mutex>
#include <vector>

namespace b21teams::interjections {
namespace {
enum class Kind { Begin, End, Spoken, SceneEnd };
struct Signal {
    Kind kind;
    RE::TESFormID form;
    std::uint32_t phaseOrSpeaker{};
    std::uint32_t response{};
};
struct Branch {
    RE::TESFormID scene;
    std::uint32_t phase;
    RE::TESFormID topic;
    bool playerDialogue;
    bool spoken{};
};
RE::TESFormID followersID{};
std::mutex mutex;
bool listening{};
std::vector<Signal> pending;
std::vector<Branch> branches;

// TEMP recruited settlers' missing voices: each line a settler starts, whether they are on the team, and whether its first
// response has a voice file. Remove once the user's run has settled it.
void LogSettlerLine(const RE::TESTopicInfoEvent& event)
{
    static auto* settlers = forms::LookupForm<RE::TESFaction>(0x0337F3, "Fallout4.esm");
    auto* actor = event.speakerRef ? event.speakerRef->As<RE::Actor>() : nullptr;
    auto* info = RE::TESForm::GetFormByID<RE::TESTopicInfo>(event.topicInfoFormID);
    if (!actor || !info || !settlers || !actor->IsInFaction(settlers)) return;
    auto* recorded = info->dataInfo ? info->dataInfo : info;
    const auto* file = recorded->GetFile(0);
    const auto* base = actor->GetNPC();
    const auto* voice = base ? base->GetObjectVoiceType() : nullptr;
    const auto* quest = info->parentTopic ? info->parentTopic->ownerQuest : nullptr;
    if (!file || !voice) return;
    const auto path = std::format("Sound\\Voice\\{}\\{}\\{:08X}_1", file->GetFilename(), voice->formEditorID.c_str(),
        recorded->GetLocalFormID());
    const bool found = std::ranges::any_of(std::array{".fuz", ".xwm", ".wav"},
        [&](const char* type) { return static_cast<bool>(RE::BSResourceNiBinaryStream{(path + type).c_str()}); });
    const auto* player = RE::PlayerCharacter::GetSingleton();
    spdlog::info("TEMP settler line: {:08X} on team {} commanded {} quest {} subtype {} info {:08X} voice file {} {}",
        actor->GetFormID(), (actor->niFlags.flags & (1U << 26)) != 0,
        player && player->actorDoingPlayerCommand.get().get() == actor, quest ? quest->GetFormEditorID() : "none",
        info->parentTopic ? info->parentTopic->data.subtype : 0, info->GetFormID(), path, found ? "found" : "MISSING");
}

class Source final : public RE::BSTEventSink<RE::TESSceneEvent>,
                     public RE::BSTEventSink<RE::TESScenePhaseEvent>,
                     public RE::BSTEventSink<RE::TESTopicInfoEvent> {
    RE::BSEventNotifyControl ProcessEvent(const RE::TESSceneEvent& event, RE::BSTEventSource<RE::TESSceneEvent>*) override
    {
        if (event.eventType == RE::TESSceneEvent::EventType::kEnd) {
            std::lock_guard lock(mutex);
            if (listening) pending.push_back({Kind::SceneEnd, event.sceneFormID});
        }
        return RE::BSEventNotifyControl::kContinue;
    }

    RE::BSEventNotifyControl ProcessEvent(const RE::TESScenePhaseEvent& event,
        RE::BSTEventSource<RE::TESScenePhaseEvent>*) override
    {
        std::lock_guard lock(mutex);
        if (listening) {
            const bool begin = event.eventType == RE::TESScenePhaseEvent::EventType::kBegin;
            // A short phase can finish and the input can reset before the next player update.
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const auto choice = player ? static_cast<unsigned>(player->playerDialogueInput.underlying()) : 4u;
            pending.push_back({begin ? Kind::Begin : Kind::End, event.sceneFormID, event.phaseIndex, choice});
        }
        return RE::BSEventNotifyControl::kContinue;
    }

    RE::BSEventNotifyControl ProcessEvent(const RE::TESTopicInfoEvent& event,
        RE::BSTEventSource<RE::TESTopicInfoEvent>*) override
    {
        if (event.eventType == RE::TESTopicInfoEvent::EventType::kBegin) LogSettlerLine(event);
        {
            std::lock_guard lock(mutex);
            if (!listening) return RE::BSEventNotifyControl::kContinue;
            // The lead can leave the scene before the final voice event reaches the player update.
            if (event.eventType == RE::TESTopicInfoEvent::EventType::kBegin && event.speakerRef)
                pending.push_back({Kind::Spoken, event.topicInfoFormID, event.speakerRef->GetFormID()});
        }
        NotifySpeech(event);
        return RE::BSEventNotifyControl::kContinue;
    }
} source;

RE::TESTopic* ChosenTopic(RE::BGSSceneAction& action, unsigned response)
{
    using Flag = RE::BGSSceneAction::Flag;
    constexpr std::array routed{Flag::kPlayerUseDialogueSubtypePositive, Flag::kPlayerUseDialogueSubtypeNegative,
        Flag::kPlayerUseDialogueSubtypeNeutral, Flag::kPlayerUseDialogueSubtypeQuestion};
    switch (action.GetActionType()) {
    case RE::SCENE_ACTION_TYPE::kDialogue:
        if (action.flags.any(Flag::kUseDialogueSubtype)) return nullptr;
        return static_cast<RE::BGSSceneActionDialogue&>(action).topic;
    case RE::SCENE_ACTION_TYPE::kNPCResponse:
        if (response >= routed.size() || action.flags.any(routed[response])) return nullptr;
        return static_cast<RE::BGSSceneActionNPCResponseDialogue&>(action).responseTopics[response];
    default:
        return nullptr;
    }
}

void Begin(RE::BGSScene& scene, const Signal& signal, RE::Actor* lead)
{
    if (!scene.parentQuest) return;
    const auto* definition = &scene;
    while (definition->templateScene) definition = definition->templateScene;
    const bool dialogue = (definition->flags & (1u << static_cast<unsigned>(RE::BGSScene::FLAG::kPlayerDialogue))) != 0;
    if (!dialogue && !lead) return;
    for (auto* action : scene.actions) {
        if (!action || action->startPhase != signal.phaseOrSpeaker) continue;
        auto* topic = ChosenTopic(*action, signal.response);
        if (!topic || !CompanionTopic(*topic)) continue;
        const auto ref = scene.parentQuest->GetAliasedRef(action->actorID).get();
        if (ref ? ref.get() != lead : !dialogue) continue;
        branches.push_back({signal.form, action->endPhase, topic->GetFormID(), dialogue});
    }
}

void Spoken(RE::PlayerCharacter& player, RE::Actor& lead, RE::TESFormID infoID)
{
    auto* info = RE::TESForm::GetFormByID<RE::TESTopicInfo>(infoID);
    auto* topic = info ? info->parentTopic : nullptr;
    if (!topic) return;
    for (auto& branch : branches) {
        if (branch.topic != topic->GetFormID()) continue;
        if (auto* scene = RE::TESForm::GetFormByID<RE::BGSScene>(branch.scene); scene && !branch.spoken)
            QueueTopic(*topic, scene, &lead);
        branch.spoken = true;
        return;
    }
    auto* scene = lead.GetCurrentScene();
    if (!scene) scene = player.GetCurrentScene();
    if (scene && scene->parentQuest == topic->ownerQuest && CompanionTopic(*topic)) QueueTopic(*topic, scene, &lead);
}
}

void InstallSource()
{
    followersID = forms::LookupFormID(0x0289E4, "Fallout4.esm");
    if (auto* events = RE::TESSceneEvent::GetEventSource()) events->RegisterSink(&source);
    if (auto* events = RE::TESScenePhaseEvent::GetEventSource()) events->RegisterSink(&source);
    if (auto* events = RE::TESTopicInfoEvent::GetEventSource()) events->RegisterSink(&source);
}

void ResetSource()
{
    std::lock_guard lock(mutex);
    listening = false;
    pending.clear();
    branches.clear();
}

void PollSource(RE::PlayerCharacter& player)
{
    std::vector<Signal> signals;
    {
        std::lock_guard lock(mutex);
        listening = followersID != 0;
        if (pending.empty()) return;
        signals.swap(pending);
    }
    auto* followers = RE::TESForm::GetFormByID<RE::TESQuest>(followersID);
    if (!followers) {
        branches.clear();
        return;
    }
    const auto ref = followers->GetAliasedRef(0).get();
    auto* lead = ref ? ref->As<RE::Actor>() : nullptr;
    const auto* base = lead ? lead->GetNPC() : nullptr;
    if (lead && (api::Owns(lead) || companionteam::IsIgnored(lead->GetFormID(), base ? base->GetFormID() : 0))) {
        branches.clear();
        return;
    }
    for (const auto& signal : signals) {
        if (signal.kind == Kind::Spoken) {
            if (lead && lead->GetFormID() == signal.phaseOrSpeaker) Spoken(player, *lead, signal.form);
            continue;
        }
        if (signal.kind == Kind::Begin) {
            if (auto* scene = RE::TESForm::GetFormByID<RE::BGSScene>(signal.form)) Begin(*scene, signal, lead);
            continue;
        }
        std::erase_if(branches, [&](const Branch& branch) {
            if (branch.scene != signal.form) return false;
            if (signal.kind == Kind::SceneEnd) return true;
            if (branch.phase != signal.phaseOrSpeaker) return false;
            if (branch.playerDialogue && !branch.spoken) {
                auto* scene = RE::TESForm::GetFormByID<RE::BGSScene>(branch.scene);
                auto* topic = RE::TESForm::GetFormByID<RE::TESTopic>(branch.topic);
                if (scene && topic) QueueTopic(*topic, scene, nullptr);
            }
            return true;
        });
    }
}
}
