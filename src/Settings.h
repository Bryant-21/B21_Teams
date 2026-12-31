#pragma once

#include "fusionframework/Config.h"

#include <array>
#include <functional>

namespace RE {
class BGSPerk;
}

namespace b21teams::settings {

// Data/F4SE/Plugins/B21_Teams.toml, written from the shipped defaults when missing. Any thread; re-read at most
// once a second.
fusionframework::config::Document Load();
fusionframework::config::Store& Store();

// Ids are saved in players' FusionUI.toml; `key` is the default, in fusionui::keys::Hotkey codes.
inline constexpr auto kHotkeyProvider = "B21_Teams";
struct Hotkey {
    const char* id;
    const char* label;
    int key;
};
inline constexpr std::array kPromptKeys{ Hotkey{ "TeamPrompt", "TEAM and RECRUIT prompt", 0 },
                                        Hotkey{ "TeamPromptPad", "TEAM and RECRUIT prompt (controller)", 0 } };
inline constexpr std::array kLeadKeys{ Hotkey{ "MakeLead", "Make companion lead", 'K' },
                                      Hotkey{ "MakeLeadPad", "Make companion lead (controller)", 0 } };
inline constexpr std::array kOrderKeys{ Hotkey{ "TeamOrders", "Team orders", 'Y' },
                                       Hotkey{ "TeamOrdersPad", "Team orders (controller)", 0 } };
inline constexpr std::array kSwitchKeys{ Hotkey{ "SwitchControl", "Switch control", 0 },
                                        Hotkey{ "SwitchControlPad", "Switch control (controller)", 0 } };
inline constexpr std::array kHoldKeys{ Hotkey{ "HoldPosition", "Hold position", 0 },
                                      Hotkey{ "HoldPositionPad", "Hold position (controller)", 0 } };

// `prompts`: the perk with the TEAM, HELP UP and RECRUIT choices.
void RegisterHotkeys(RE::BGSPerk* prompts, std::function<void()> lead, std::function<void()> orders);

// Teams under MOD SETTINGS > Fusion (SettingsPage.cpp, which the settings preview also builds). Call at plugin load.
void RegisterPage();

} // namespace b21teams::settings
