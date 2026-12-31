#include "pch.h"
#include "Settings.h"
#include "Control.h"
#include "UiText.h"

#include "fusionframework/ActivateChoices.h"
#include "fusionframework/PluginToml.h"
#include "fusionui/Keybindings.h"

#include <array>
#include <charconv>
#include <format>

namespace b21teams::settings {
namespace {
using fusionframework::config::Document;

constexpr unsigned char kShipped[] = {
#include "B21_Teams.toml.h"
};
const std::string_view kShippedText{ reinterpret_cast<const char*>(kShipped), sizeof(kShipped) };

} // namespace

fusionframework::config::Store& Store()
{
    static fusionframework::config::Store store{ fusionframework::config::PluginTomlPath("B21_Teams"), kShippedText };
    return store;
}

namespace {

// "<virtual-key>,0" to the key code; 0 for unbound or malformed.
int ParseKey(std::string_view value)
{
    const auto comma = value.find(',');
    const auto number = value.substr(0, comma);
    int key{};
    const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), key);
    if (error != std::errc{} || end != number.data() + number.size() || key < 0 || key > 255 ||
        (comma != std::string_view::npos && value.substr(comma + 1) != "0")) return 0;
    return key;
}

// Up to 1.6 the keys were in B21_Teams.toml; a key the player changed there moves to FusionUI.toml once.
void MoveKeys()
{
    const auto old = Store().Load();
    if (!old.Table("Controls")) return;
    const std::array keys{ ParseKey(old.GetString("Controls", "sLeadCompanionKey", "75,0")),
                           fusionui::keys::FromGamepadMask(static_cast<unsigned>(old.GetInt("Controls", "iLeadCompanionGamepad", 0))) };
    fusionframework::config::Store shared{ fusionframework::config::PluginTomlPath("FusionUI"), "" };
    const bool moved = shared.Update([&](Document& doc) {
        for (std::size_t i = 0; i < keys.size(); ++i) {
            const auto saved = std::format("{}.{}", kHotkeyProvider, kLeadKeys[i].id);
            if (keys[i] != kLeadKeys[i].key && !doc.Has("Hotkeys", saved)) doc.Set("Hotkeys", saved, std::format("{},0", keys[i]));
        }
    });
    if (!moved) {
        spdlog::warn("companion team: could not move the lead key to FusionUI.toml; trying again next start");
        return;
    }
    Store().Update([](Document& doc) { doc.Root().as_table().erase("Controls"); });
}

} // namespace

Document Load()
{
    return Store().Load();
}

void RegisterHotkeys(RE::BGSPerk* prompts, std::function<void()> lead, std::function<void()> orders)
{
    MoveKeys();
    const auto label = i18n::Text("Teams");
    const auto bind = [&](const auto& keys, const std::function<void()>& pressed) {
        for (const auto& key : keys)
            fusionui::keys::RegisterHotkey(kHotkeyProvider, label.c_str(), { key.id, i18n::Text(key.label), key.key }, pressed);
    };
    const auto promptKey = [](const Hotkey& key) { return fusionui::keys::Hotkey{ key.id, i18n::Text(key.label), key.key }; };
    if (!fusionframework::activatechoices::AddPerkKeys(prompts, kHotkeyProvider, label.c_str(), promptKey(kPromptKeys[0]), promptKey(kPromptKeys[1])))
        spdlog::warn("companion team: the TEAM prompt has no key of its own");
    bind(kLeadKeys, lead);
    bind(kOrderKeys, orders);
    bind(kSwitchKeys, control::SwitchPressed);
    bind(kHoldKeys, control::HoldPressed);
}

} // namespace b21teams::settings
