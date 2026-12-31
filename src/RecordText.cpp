#include "pch.h"
#include "RecordText.h"
#include "UiText.h"

#include "fusionframework/Hooks.h"

#include <cstddef>
#include <optional>
#include <vector>

namespace b21teams::recordtext {
namespace {
constexpr auto kPlugin = "B21_Teams.esp";

// Game layouts CommonLib only declares (unchanged in AE 1.11.240).
struct Button {
    RE::BGSLocalizedString text;
    RE::TESCondition conditions;
};
struct ActivateChoice {
    std::uintptr_t* vtable;
    RE::BGSPerk* perk;
    std::uint16_t id;
    std::byte padding[6];
    RE::BGSLocalizedString label;
};
struct EntryPoint {
    std::uintptr_t* vtable;
    std::byte head[0x10];
    ActivateChoice* data;
};
static_assert(offsetof(ActivateChoice, id) == 0x10 && offsetof(ActivateChoice, label) == 0x18);
static_assert(offsetof(EntryPoint, data) == 0x18);

using TypeOf = std::uint32_t (*)(const void*);
constexpr std::uint32_t kEntryPointEntry = 2, kActivateChoiceData = 4;

RE::BGSMessage *followMenu{}, *waitMenu{}, *driveMenu{}, *followDriveMenu{};
RE::BGSPerk* interaction{};

// `drive`: the fifth button of the two menus shown with B21_Vehicles (Follow me in a vehicle / Stop driving).
void SetMenu(RE::BGSMessage* menu, const std::string& first, std::optional<std::string> drive = std::nullopt)
{
    if (!menu) return;
    menu->fullName = i18n::Text("Team");
    std::vector texts{first, i18n::Text("Carry equipment"), i18n::Text("Lead the team"), i18n::Text("Send home")};
    if (drive) texts.push_back(std::move(*drive));
    texts.push_back(i18n::Text("Never mind"));
    std::size_t index{};
    for (auto* item : menu->buttonList) {
        if (index == texts.size()) break;
        if (auto* button = reinterpret_cast<Button*>(item)) button->text = texts[index];
        ++index;
    }
}

void SetPrompts()
{
    if (!interaction) return;
    for (auto* item : interaction->perkEntries) {
        auto* entry = reinterpret_cast<EntryPoint*>(item);
        if (!entry || reinterpret_cast<TypeOf>(entry->vtable[4])(entry) != kEntryPointEntry || !entry->data ||
            reinterpret_cast<TypeOf>(entry->data->vtable[1])(entry->data) != kActivateChoiceData) continue;
        TranslatePrompt(*entry->data);
    }
}

// A message's body is read from the plugin file each time it shows, so it can't be set on the form.
using Describe = std::uint32_t (*)(const RE::BGSMessage*, RE::BSFixedString&);
Describe originalDescribe{};
std::uint32_t DescribeMessage(const RE::BGSMessage* message, RE::BSFixedString& out)
{
    const auto unresolved = originalDescribe(message, out);
    if (message && (message == followMenu || message == driveMenu || message == followDriveMenu)) out = i18n::Text("What do you need?");
    else if (message && message == waitMenu) out = i18n::Text("Ready to move?");
    return unresolved;
}
}

void Apply()
{
    SetMenu(followMenu, i18n::Text("Wait here"));
    SetMenu(followDriveMenu, i18n::Text("Wait here"), i18n::Text("Follow me in a vehicle"));
    SetMenu(driveMenu, i18n::Text("Wait here"), i18n::Text("Stop driving"));
    SetMenu(waitMenu, i18n::Text("Follow me"));
    SetPrompts();
}

void Install()
{
    followMenu = forms::LookupForm<RE::BGSMessage>(0x00080F, kPlugin);
    waitMenu = forms::LookupForm<RE::BGSMessage>(0x000810, kPlugin);
    driveMenu = forms::LookupForm<RE::BGSMessage>(0x000812, kPlugin);
    followDriveMenu = forms::LookupForm<RE::BGSMessage>(0x000813, kPlugin);
    interaction = forms::LookupForm<RE::BGSPerk>(0x000801, kPlugin);
    if (followMenu && waitMenu)
        fusionframework::hooks::Install({RE::ID::BGSMessage::GetConvertedDescription, reinterpret_cast<void*>(&DescribeMessage),
            reinterpret_cast<void**>(&originalDescribe)}, "team menu text");
    Apply();
}
}
