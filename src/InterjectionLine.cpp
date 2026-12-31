#include "pch.h"
#include "InterjectionLine.h"
#include "GameIDs.h"

#include <cstring>
#include <mutex>
#include <string_view>

namespace b21teams::interjections {
namespace {
bool SceneTopic(RE::TESTopic& topic)
{
    return topic.topicInfos && topic.ownerQuest && !topic.IsDeleted() &&
        topic.data.type == static_cast<std::int8_t>(RE::DIALOGUE_TYPE::kSceneDialogue);
}

// London's comments name only the speaker: its comment quest, and one topic of a main quest.
bool LondonComments(const RE::TESTopic& topic)
{
    static const auto quest = forms::LookupFormID(0x32AC46, "LondonWorldSpace.esm");
    static const auto comment = forms::LookupFormID(0x32ACB7, "LondonWorldSpace.esm");
    return (quest && topic.ownerQuest->GetFormID() == quest) || (comment && topic.GetFormID() == comment);
}

struct CompanionGate {
    bool matches{};
    // The one condition a light member may fail.
    const RE::TESConditionItem* currentCompanion{};
};

CompanionGate FindGate(RE::TESTopicInfo& info, RE::PlayerCharacter& player, bool london)
{
    static auto* faction = forms::LookupForm<RE::TESFaction>(0x023C01, "Fallout4.esm");
    static auto* distance = forms::LookupForm<RE::TESGlobal>(0x16650C, "Fallout4.esm");
    if (!faction || !distance || info.IsDeleted() || info.dataInfo || !info.responses.head ||
        (info.GetFormFlags() & RE::TESTopicInfo::kInfoGroup)) return {};

    const RE::TESConditionItem* gate{};
    bool identified{}, nearby{};
    for (auto* item = info.objConditions.head; item; item = item->next) {
        const auto& data = item->data;
        // An OR group could let a different speaker pass without the identity check.
        if (data.compareOr) return {};
        if (*data.object != RE::CONDITIONITEMOBJECT::kSelf || data.aliasParams || data.packDataParams ||
            data.swapsSubjectAndTarget) continue;
        const auto function = *data.functionData.function;
        const auto* param = data.functionData.param[0];
        if (function == RE::SCRIPT_OUTPUT::kScript_GetDistance && param == &player &&
            data.valueIsGlobal && data.global == distance && data.condition == 4) nearby = true;
        if (data.valueIsGlobal || data.condition != 0 || data.value != 1.0F) continue;
        if (function == RE::SCRIPT_OUTPUT::kScript_GetIsID && param) identified = true;
        if (function == RE::SCRIPT_OUTPUT::kScript_GetInFaction && param == faction) gate = item;
    }
    return {identified && (london || (nearby && gate)), gate};
}

bool SafeScripts(RE::TESTopicInfo& info)
{
    auto* game = RE::GameVM::GetSingleton();
    const auto vm = game ? game->GetVM() : nullptr;
    if (!vm) return false;
    // A topic fragment can run even when no Papyrus object is bound to the response yet.
    auto& fragments = game->fragmentSystem;
    {
        std::lock_guard lock(fragments.kTopicInfoFragmentSpinLock);
        const auto entry = fragments.topicInfoFragments.find(info.GetFormID());
        if (entry != fragments.topicInfoFragments.end() && entry->second &&
            (entry->second->beginFragment || entry->second->endFragment)) return false;
    }
    auto& handles = vm->GetObjectHandlePolicy();
    const auto handle = handles.GetHandleForObject(RE::BSScript::GetVMTypeID<RE::TESTopicInfo>(), &info);
    if (handle == handles.EmptyHandle()) return false;
    auto& policy = vm->GetObjectBindPolicy();
    std::lock_guard lock(policy.attachedScriptsLock);
    const auto scripts = policy.attachedScripts.find(handle);
    if (scripts == policy.attachedScripts.end()) return true;
    // Vanilla left these inert affinity markers on otherwise ordinary responses.
    constexpr std::string_view marker = "CA_Interjection_";
    for (const auto& script : scripts->second) {
        if (!script || _strnicmp(script->scriptName.c_str(), marker.data(), marker.size()) != 0) return false;
    }
    return true;
}

bool SafeResponse(RE::TESTopicInfo& info, RE::Actor& member)
{
    using Flags = RE::TOPIC_INFO_DATA::TOPIC_INFO_FLAGS;
    constexpr auto allowed = static_cast<unsigned>(Flags::kSayOnce) | static_cast<unsigned>(Flags::kForceSubtitle);
    if ((info.data.flags.underlying() & ~allowed) || (info.IsSayOnce() && info.saidOnce) ||
        info.data.timeUntilReset || info.resetGlobal || info.GetScene() || info.GetParentInfoGroup() ||
        info.GetChallengeLevel() != RE::TESTopicInfo::CHARISMA_CHALLENGE_DIFFICULTY::kNone ||
        info.GetSuccessLevel() != RE::TESTopicInfo::CHARISMA_CHALLENGE_SUCCESS::kNone) return false;
    if (auto* speaker = info.GetSpeaker(); speaker && speaker != member.GetObjectReference()) return false;
    static REL::Relocation<void(const RE::TESTopicInfo*, std::uint16_t&, std::uint16_t&)> stages{ids::Interjection::GetQuestStages};
    std::uint16_t begin{}, end{};
    stages(&info, begin, end);
    if (begin != 0xFFFF || end != 0xFFFF) return false;
    const auto* text = info.responses.head->GetResponseText();
    return text && *text && SafeScripts(info);
}
}

bool CompanionTopic(RE::TESTopic& topic)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || !SceneTopic(topic)) return false;
    const bool london = LondonComments(topic);
    for (std::uint32_t i = 0; i < topic.numTopicInfos; ++i) {
        auto* info = topic.topicInfos[i];
        if (info && info->parentTopic == &topic && FindGate(*info, *player, london).matches) return true;
    }
    return false;
}

RE::TESTopicInfo* PickLine(RE::TESTopic& topic, RE::Actor& member, RE::PlayerCharacter& player)
{
    if (!SceneTopic(topic)) return nullptr;
    const bool london = LondonComments(topic);
    for (std::uint32_t i = 0; i < topic.numTopicInfos; ++i) {
        auto* info = topic.topicInfos[i];
        if (!info || info->parentTopic != &topic) continue;
        const auto gate = FindGate(*info, player, london);
        if (!gate.matches) continue;

        RE::ConditionCheckParams params{&member, &player, topic.ownerQuest, topic.ownerQuest->startEventData};
        if (topic.data.subtype != static_cast<std::uint16_t>(RE::DIALOGUE_SUBTYPE::kSceneDialogue_Custom) &&
            !topic.ownerQuest->objConditions.IsTrue(params)) continue;
        auto* item = info->objConditions.head;
        while (item && (item == gate.currentCompanion || item->IsTrue(params))) item = item->next;
        if (!item && SafeResponse(*info, member)) return info;
    }
    return nullptr;
}
}
