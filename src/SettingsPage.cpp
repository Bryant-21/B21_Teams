#include "Settings.h"
#include "AffinityRules.h"
#include "CompanionIcons.h"
#include "FormationRules.h"
#include "TeamOverlay.h"
#include "UiText.h"

#include "fusionui/FusionUI.h"
#include "fusionui/Keybindings.h"
#include "fusionui/Settings.h"
#include "fusionui/modern/SkinWidgets.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace b21teams::settings {
namespace {
namespace theme = fusionui::modern::theme;
namespace w = fusionui::modern::w;
namespace icon = fusionui::modern::icon;
using fusionframework::config::Document;

// Values are CompanionPortraitRules.h's Parse* names; labels are in translations/B21_Teams.labels.txt.
constexpr std::array styleValues{ "realistic", "cartoon", "hudtint", "silhouette", "greyscale" };
constexpr std::array styleLabels{ "Realistic", "Cartoon", "HUD Tint", "Silhouette", "Greyscale" };
constexpr std::array shapeValues{ "square", "rounded", "circle" };
constexpr std::array shapeLabels{ "Square", "Rounded", "Circle" };
constexpr std::array framingValues{ "shoulders", "headshot" };
constexpr std::array framingLabels{ "Head and Shoulders", "Headshot" };
constexpr std::array backgroundValues{ "none", "grey", "hud", "solidgrey", "solidhud" };
constexpr std::array backgroundLabels{ "None", "Grey", "HUD Color", "Solid Grey", "Solid HUD" };
constexpr std::array sourceValues{ "rendered", "custom", "random", "curated" };
constexpr std::array sourceLabels{ "Rendered", "Custom", "Random", "Curated" };
constexpr std::array sizes{ 50, 75, 100, 125, 150, 200 };
constexpr std::array sizeLabels{ "50%", "75%", "100%", "125%", "150%", "200%" };

constexpr std::array distanceValues{ "close", "medium", "far" };
constexpr std::array distanceLabels{ "Close", "Medium", "Far" };

enum class Kind { kToggle, kChoice, kSize, kPercent, kNumber, kIgnore, kKey, kMove };

struct Row {
    Kind kind;
    const char* table;
    const char* key;
    std::string label, help;
    bool on = false;
    const char* fallback = "";
    std::span<const char* const> values{}, labels{};
    int minimum{}, maximum{}, initial{};
};
struct Group {
    std::string title;
    std::vector<Row> rows;
    // Shown with the category's master off: these settings act without it.
    bool independent = false;
};
// A Fusion HUD feature page: its master switches first, then its groups, the advanced ones last.
struct Category {
    const char* id;
    std::string title, summary;
    const char* glyph;
    std::vector<Row> masters;
    std::vector<Group> groups;
};

Row Toggle(const char* table, const char* key, std::string label, std::string help, bool on)
{
    return { Kind::kToggle, table, key, std::move(label), std::move(help), on };
}
Row Choice(const char* key, std::string label, std::string help, const char* fallback, std::span<const char* const> values,
           std::span<const char* const> labels)
{
    return { Kind::kChoice, "HUD", key, std::move(label), std::move(help), false, fallback, values, labels };
}

// Built per call, so a language change shows at once.
std::vector<Category> Categories()
{
    return {
        { "@team", i18n::Text("Companions"), i18n::Text("Team size, commands and who never joins"), icon::People,
          { Toggle("Companions", "bMultipleCompanions", i18n::Text("Multiple companions"),
                   i18n::Text("A lead companion plus companions in light slots. Off: companions work as in the base game; the team HUD still shows them."), true) },
          { { i18n::Text("Team Size"),
              { { Kind::kNumber, "Companions", "iLightCompanionSlots", i18n::Text("Light companion slots"),
                  i18n::Text("Choose 1 to 16 slots beside the lead and Dogmeat. Lowering this sends extra members home."),
                  false, "", {}, {}, 1, 16, 16 },
                { Kind::kNumber, "Companions", "iMemberCarryBonus", i18n::Text("Carry weight bonus"),
                  i18n::Text("Extra capacity for each light member. Zero keeps the normal carry limit."), false, "", {}, {}, 0, 500, 0 },
                Toggle("Companions", "bRecruitSettlers", i18n::Text("Recruit settlers"),
                       i18n::Text("RECRUIT on a friendly settler, or Team orders aimed at one, takes them into a light slot. A settler busy trading shows no RECRUIT: use Team orders. They keep their settlement job, never lead, and Send home walks them back."),
                       true) } },
            { i18n::Text("Affinity"),
              { { Kind::kChoice, "Companions", "sAffinityMode", i18n::Text("Affinity"),
                  i18n::Text("How what you do changes the lead's and light members' affinity. Off: no change. Likes only: dislikes are ignored. "
                             "Flipped: likes and dislikes swap. A member's own choice in the team menu comes first; affinity they have stays."),
                  false, "normal", affinity::kValues, affinity::kLabels } } },
            { i18n::Text("Dialogue"),
              { Toggle("Companions", "bCompanionInterjections", i18n::Text("Companion comments"),
                       i18n::Text("Let nearby team members take turns saying their own recorded lines in conversations."), false) } },
            { i18n::Text("Following"),
              { { Kind::kChoice, "Companions", "sFollowDistance", i18n::Text("Follow distance"),
                  i18n::Text("How close light members stay to you on foot."), false, "medium", distanceValues, distanceLabels },
                { Kind::kChoice, "Companions", "sFormation", i18n::Text("Formation"),
                  i18n::Text("Arrange light members outdoors. Follow distance controls spacing."), false, "normal",
                  formation::kValues, formation::kLabels },
                Toggle("Companions", "bStaggerFollow", i18n::Text("Stagger by slot"),
                       i18n::Text("Give nearby slots slightly different distances so they spread out."), true),
                Toggle("Companions", "bUnstickMembers", i18n::Text("Catch up distant members"),
                       i18n::Text("Move stragglers behind you in the same world or room when they are free to follow."), true),
                { Kind::kNumber, "Companions", "iUnstickDistance", i18n::Text("Catch-up distance"),
                  i18n::Text("Distance in game units for catch-up and Come to me."), false, "", {}, {}, 1000, 8000, 3000 },
                Toggle("Companions", "bUnstickLead", i18n::Text("Catch up the lead and Dogmeat"),
                       i18n::Text("Include the vanilla followers in automatic distance checks."), false) } },
            { i18n::Text("Commands"),
              { { Kind::kKey, "", kLeadKeys[0].id, i18n::Text(kLeadKeys[0].label),
                  i18n::Text("Makes the companion under your crosshair the team's lead. Also on the Keybindings page.") },
                { Kind::kKey, "", kLeadKeys[1].id, i18n::Text(kLeadKeys[1].label),
                  i18n::Text("Makes the companion under your crosshair the team's lead. Also on the Keybindings page.") } } },
            { i18n::Text("Advanced"),
              { { Kind::kIgnore, "Companions", "sTeamIgnore", i18n::Text("Never team members"),
                  i18n::Text("Actors never counted as team members, on the team HUD too: ObjectID:Plugin of an NPC or placed actor, comma-separated.") } },
              true } } },
        { "@orders", i18n::Text("Orders"), i18n::Text("Team orders and power armor"), icon::Keyboard,
          { Toggle("Commands", "bTeamOrders", i18n::Text("Team orders"),
                   i18n::Text("Aim at a member for individual orders, at power armor to pick a pilot, or elsewhere for group orders."), true) },
          { { i18n::Text("Keybindings"),
              { { Kind::kKey, "", kOrderKeys[0].id, i18n::Text(kOrderKeys[0].label), i18n::Text("Bind a key for team orders.") },
                { Kind::kKey, "", kOrderKeys[1].id, i18n::Text(kOrderKeys[1].label), i18n::Text("Bind a controller button for team orders.") },
                { Kind::kKey, "", kPromptKeys[0].id, i18n::Text(kPromptKeys[0].label),
                  i18n::Text("The key of the TEAM and RECRUIT prompt only. Unbound: your Reload key. Also on the Keybindings page.") },
                { Kind::kKey, "", kPromptKeys[1].id, i18n::Text(kPromptKeys[1].label),
                  i18n::Text("The button of the TEAM and RECRUIT prompt only. Unbound: your Reload button. Also on the Keybindings page.") } } },
            { i18n::Text("Take control"),
              { Toggle("Commands", "betaTeamControl", i18n::Text("Take control (beta)"),
                       i18n::Text("Play as a team member from their menu or with Switch control. Unfinished: first-person arms, aiming and reloading have problems."), false),
                { Kind::kKey, "", kSwitchKeys[0].id, i18n::Text(kSwitchKeys[0].label),
                  i18n::Text("Aim at a member to take control. Press again to return to your character.") },
                { Kind::kKey, "", kSwitchKeys[1].id, i18n::Text(kSwitchKeys[1].label),
                  i18n::Text("Aim at a member to take control. Press again to return to your character.") },
                { Kind::kKey, "", kHoldKeys[0].id, i18n::Text(kHoldKeys[0].label),
                  i18n::Text("Return to your character and leave the member waiting here.") },
                { Kind::kKey, "", kHoldKeys[1].id, i18n::Text(kHoldKeys[1].label),
                  i18n::Text("Return to your character and leave the member waiting here.") } }, true },
            { i18n::Text("Power armor"),
              { Toggle("Commands", "bPowerArmorOrders", i18n::Text("Power armor orders"),
                       i18n::Text("Let members enter free frames or exit their armor. Aim at your own frame to assign it."), true) }, true },
            { i18n::Text("Send home"),
              { Toggle("Commands", "bSendHomeChoice", i18n::Text("Choose where they go"),
                       i18n::Text("Send home asks where: a settlement you pick, their own home, or the settlement you are standing in."), false) }, true } } },
        { "@care", i18n::Text("Care"), i18n::Text("Help for downed members"), icon::Heart,
          { Toggle("Care", "bReviveMembers", i18n::Text("Revive downed members"),
                   i18n::Text("Let another member help, or use Help up to spend your own medical supplies."), true) },
          { { i18n::Text("Recovery"),
              { { Kind::kNumber, "Care", "iSelfReviveSeconds", i18n::Text("Self-recovery delay"),
                  i18n::Text("Seconds before a downed member can recover on their own once combat is over."), false, "", {}, {}, 1, 120, 20 },
                Toggle("Care", "bReviveUsesItems", i18n::Text("Use medical supplies"),
                       i18n::Text("Automatic recovery costs the downed member a Stimpak or robot repair kit."), false),
                Toggle("Care", "bReviveLowHealth", i18n::Text("Revive at low health"),
                       i18n::Text("Revived members get up with 30% health instead of the game's full health. Dogmeat always gets full health."), false),
                Toggle("Care", "bReviveLead", i18n::Text("Include the lead and Dogmeat"),
                       i18n::Text("Apply these recovery rules to vanilla followers too."), false) } } } },
        { "@outfits", i18n::Text("Outfits"), i18n::Text("Combat, town and home clothes"), icon::Gear,
          { Toggle("Outfits", "bMemberOutfits", i18n::Text("Member outfits"),
                   i18n::Text("Use Outfits in a member's menu to save or wear items they carry."), false) },
          { { i18n::Text("Equipment"),
              { Toggle("Outfits", "bAutoSwitchOutfits", i18n::Text("Change outfits automatically"),
                       i18n::Text("Switch to saved outfits for combat, safe towns and interiors, or going home."), true),
                Toggle("Outfits", "bHideHelmetOutOfCombat", i18n::Text("Hide helmets outside combat"),
                       i18n::Text("Set the default for members without their own helmet preference."), false) } } } },
        { "@hud", i18n::Text("HUD"), i18n::Text("Team rows and their icons"), icon::Hud,
          { Toggle("HUD", "bCompanionHUD", i18n::Text("Companion team HUD"), i18n::Text("Team rows with health and radiation over your health bar."), true) },
          { { i18n::Text("Rows"),
              { Toggle("HUD", "bCompanionWeaponIcon", i18n::Text("Weapon icon"),
                       i18n::Text("A picture of each member's equipped weapon beside their row, drawn like the weapon condition art."), true),
                Toggle("HUD", "bCompanionStatusIcons", i18n::Text("Status icons"),
                       i18n::Text("One icon on each member's row: downed, attacking, driving, riding, holding position or busy. Following shows none."), true),
                Toggle("HUD", "bCompanionAPBar", i18n::Text("Action point bar"),
                       i18n::Text("A thin action point bar under each member's health bar."), false),
                Toggle("HUD", "bCompanionStimpakCount", i18n::Text("Stimpak count"),
                       i18n::Text("How many stimpaks each member carries, under their health bar."), false),
                Toggle("HUD", "bCompanionGrenadeCount", i18n::Text("Grenade count"),
                       i18n::Text("How many grenades and mines each member carries, under their health bar."), false),
                Toggle("HUD", "bCompanionSpeakingIcon", i18n::Text("Speaking icon"),
                       i18n::Text("A speaker icon on a member's row while they speak: dialogue, combat lines, idle chatter."), false),
                Toggle("HUD", "bCompanionCompactHUD", i18n::Text("Compact (portraits only)"),
                       i18n::Text("Portraits only, each with a health and radiation bar (square) or ring (circle); names and bars hidden."), false) } },
            { i18n::Text("Position"),
              { { Kind::kMove, "", "move", i18n::Text("Move team rows"),
                  i18n::Text("Drag the team rows anywhere on screen and set their size, in Fusion Framework's move mode.") } } } } },
        { "@portraits", i18n::Text("Portraits"), i18n::Text("Source, look and frame"), icon::Camera,
          { Toggle("HUD", "bCompanionPortraits", i18n::Text("Face portraits"),
                   i18n::Text("A still portrait of each member on their team row, from their looks and gear or from an icon list."), true) },
          { { i18n::Text("Source"),
              { Choice("sCompanionPortraitSource", i18n::Text("Portrait source"),
                       i18n::Text("Rendered: from each companion's current appearance and equipment. Custom: the lists in F4SE/Plugins/B21_Teams_Icons. "
                                  "Random: an icon from B21_Teams/Icons/FO76, which BACUP fills from your Fallout 76. Curated: the list that ships with the mod."),
                       "rendered", sourceValues, sourceLabels),
                Toggle("HUD", "bCompanionCSEIcons", i18n::Text("Companion Status Enhanced icons"),
                       i18n::Text("With Companion Status Enhanced or its Portraits Overhaul installed, its icons replace the portraits of the "
                                  "companions it has one for, whatever the source. Only your Custom pictures come first."), true) } },
            { i18n::Text("Look"),
              { Choice("sCompanionPortraitStyle", i18n::Text("Portrait style"), i18n::Text("HUD Tint and Silhouette are drawn in the HUD color; Greyscale keeps HUD Tint's greys."),
                       "realistic", styleValues, styleLabels),
                Choice("sCompanionPortraitShape", i18n::Text("Portrait shape"), i18n::Text("Rounded is a square with softly rounded corners."),
                       "rounded", shapeValues, shapeLabels),
                Choice("sCompanionPortraitFraming", i18n::Text("Portrait framing"), i18n::Text("Headshot zooms in on the face."), "headshot",
                       framingValues, framingLabels),
                Toggle("HUD", "bCompanionPortraitFaceCamera", i18n::Text("Face the camera"),
                       i18n::Text("Rendered portraits turn the companion's head and eyes to look straight at you."), false),
                { Kind::kSize, "HUD", "iCompanionPortraitSize", i18n::Text("Portrait size"),
                  i18n::Text("In percent. The name and health bar move aside to make room.") } } },
            { i18n::Text("Frame"),
              { Choice("sCompanionPortraitBackground", i18n::Text("Portrait background"),
                       i18n::Text("The tile behind each portrait. Grey and HUD Color are see-through; the solid ones are not."), "grey",
                       backgroundValues, backgroundLabels),
                { Kind::kPercent, "HUD", "iCompanionPortraitBackgroundOpacity", i18n::Text("Background opacity"),
                  i18n::Text("How see-through the tile and its drop shadow are. 100% is each background's own look; the solid ones are opaque.") },
                Toggle("HUD", "bCompanionPortraitBorder", i18n::Text("Portrait border"), i18n::Text("A HUD-colored outline around each portrait."), true),
                Toggle("HUD", "bCompanionPortraitSoftBorder", i18n::Text("Soft edges"), i18n::Text("The portrait border fades outward instead of a hard line."), false),
                Toggle("HUD", "bCompanionPortraitShadow", i18n::Text("Portrait shadow"),
                       i18n::Text("A drop shadow: the companion's shape, or the tile when a background is on."), true) } } } },
        // No master: each tweak is its own switch, and all are off (the base game) until chosen.
        { "@tweaks", i18n::Text("Follower tweaks"), i18n::Text("Ammo, damage, death and what members copy from you"), icon::Weapon,
          {},
          { { i18n::Text("Protection"),
              { Toggle("Tweaks", "bUnlimitedAmmo", i18n::Text("Unlimited ammo"),
                       i18n::Text("Members' shots use up no ammunition."), false),
                Toggle("Tweaks", "bNoPowerArmorDamage", i18n::Text("No power armor damage"),
                       i18n::Text("The power armor pieces members wear lose no condition."), false),
                Toggle("Tweaks", "bNoFallDamage", i18n::Text("No fall damage"), i18n::Text("Members take no damage from falls."), false),
                Toggle("Tweaks", "bFriendlyFire", i18n::Text("React to friendly fire"),
                       i18n::Text("Members respond to your hits like anyone else you shoot, for more realistic reactions. Off: as in the base game, they ignore your hits."), false),
                Toggle("Tweaks", "bMortalMembers", i18n::Text("Members can die"),
                       i18n::Text("Members are no longer essential or protected and can be killed. Off: the game's own rule; they are restored when this is off or they leave."), false) } },
            { i18n::Text("With you"),
              { Toggle("Tweaks", "bSyncWeaponDraw", i18n::Text("Draw weapons with you"),
                       i18n::Text("Members draw and holster their weapons when you do. A member in combat keeps theirs out."), false),
                Toggle("Tweaks", "bCatchUpOnDraw", i18n::Text("Catch up when you draw"),
                       i18n::Text("Drawing your weapon brings distant following members, the lead and Dogmeat included, to your side."), false),
                Toggle("Tweaks", "bSyncPowerArmor", i18n::Text("Power armor with you"),
                       i18n::Text("Members enter nearby free frames when you enter power armor and exit when you do. Needs power armor orders."), false) } },
            { i18n::Text("Carry and kills"),
              { Toggle("Tweaks", "bPackMule", i18n::Text("Pack mule"),
                       i18n::Text("Members carry up to 2000 before any carry weight bonus. Removed when they leave."), false),
                Toggle("Tweaks", "bKillTracker", i18n::Text("Kill tracker"),
                       i18n::Text("Count each member's kills, shown in their team status and in the Pip-Boy's STAT > TEAM."), false) } } } },
        // Either switch lends perks on its own (PerkShare.cpp), so both are masters.
        { "@perks", i18n::Text("Perks"), i18n::Text("Companions lend you their perks"), icon::Star,
          { Toggle("Companions", "bShareFo4Perks", i18n::Text("Companions share Fallout 4 perks"),
                   i18n::Text("Each companion on the team lends you their companion perk and one rank above yours of a fitting perk-chart perk while they stay. Lent ranks go back when they leave; ranks you bought stay."),
                   false),
            Toggle("Companions", "bShareGamePerks", i18n::Text("Skyrim and Fallout New Vegas characters: that game's perks"),
                   i18n::Text("A character playing with Skyrim or Fallout New Vegas/Fallout 3 perks is lent a fitting perk of that game instead, one rank above yours."),
                   false) },
          {} },
    };
}

bool Available(const Row& row) { return row.kind != Kind::kMove || teamoverlay::CanMove(); }

bool On(const Document& d, const Category& category)
{
    return category.masters.empty() ||
           std::ranges::any_of(category.masters, [&](const Row& m) { return d.GetBool(m.table, m.key, m.on); });
}

void Segmented(std::span<const char* const> labels, int current, auto&& write)
{
    std::vector<std::string> names;
    for (const auto* english : labels) names.push_back(i18n::Text(english));
    std::vector<const char*> shown;
    for (const auto& name : names) shown.push_back(name.c_str());
    if (const int clicked = w::Segmented("##choice", shown, current); clicked >= 0 && clicked != current) write(clicked);
}

void DrawRow(const Document& d, const Row& row)
{
    ImGui::PushID(row.key);
    switch (row.kind) {
    case Kind::kToggle: {
        const bool on = d.GetBool(row.table, row.key, row.on);
        w::BeginRow(row.label, on != row.on);
        if (w::Switch("##on", on)) Store().Update([&](Document& doc) { doc.Set(row.table, row.key, !on); });
        break;
    }
    case Kind::kChoice: {
        const auto value = d.GetString(row.table, row.key, row.fallback);
        // With an empty curated list that source has no button, and shows what it does: random.
        const auto labels = row.values.data() == sourceValues.data() && !icons::HasCurated() ? row.labels.first(row.labels.size() - 1) : row.labels;
        const auto found = std::ranges::find(row.values, value);
        const int current = found == row.values.end() ? -1 : static_cast<int>(std::min<std::size_t>(found - row.values.begin(), labels.size() - 1));
        w::BeginRow(row.label, value != row.fallback);
        Segmented(labels, current, [&](int clicked) {
            Store().Update([&](Document& doc) { doc.Set(row.table, row.key, std::string{ row.values[clicked] }); });
        });
        break;
    }
    case Kind::kSize: {
        const auto size = d.GetInt(row.table, row.key, 100);
        const auto at = std::ranges::find(sizes, static_cast<int>(size));
        w::BeginRow(row.label, size != 100);
        Segmented(sizeLabels, at == sizes.end() ? -1 : static_cast<int>(at - sizes.begin()),
                  [&](int clicked) { Store().Update([&](Document& doc) { doc.Set(row.table, row.key, sizes[clicked]); }); });
        break;
    }
    case Kind::kPercent: {
        const int percent = static_cast<int>(std::clamp<std::int64_t>(d.GetInt(row.table, row.key, 100), 0, 100));
        int edited = percent;
        w::BeginRow(row.label, percent != 100);
        if (w::SliderInt("##percent", edited, 0, 100, "%d%%") && edited != percent)
            Store().Update([&](Document& doc) { doc.Set(row.table, row.key, edited); });
        break;
    }
    case Kind::kNumber: {
        const int value = static_cast<int>(std::clamp<std::int64_t>(d.GetInt(row.table, row.key, row.initial), row.minimum, row.maximum));
        int edited = value;
        w::BeginRow(row.label, value != row.initial);
        if (w::SliderInt("##number", edited, row.minimum, row.maximum) && edited != value)
            Store().Update([&](Document& doc) { doc.Set(row.table, row.key, edited); });
        break;
    }
    case Kind::kIgnore: {
        std::array<char, 1024> ignore{};
        d.GetString(row.table, row.key, "").copy(ignore.data(), ignore.size() - 1);
        w::BeginRow(row.label);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputText("##text", ignore.data(), ignore.size()))
            Store().Update([&](Document& doc) { doc.Set(row.table, row.key, ignore.data()); });
        break;
    }
    case Kind::kKey:
        w::BeginRow(row.label);
        fusionui::keys::HotkeyEditor(kHotkeyProvider, row.key);
        break;
    case Kind::kMove:
        w::BeginRow(row.help);
        if (w::Button(row.label.c_str())) teamoverlay::Move();
        break;
    }
    w::EndRow(row.kind == Kind::kMove ? std::string{} : row.help);
    ImGui::PopID();
}

// Vehicles' overview tile.
bool Tile(const Category& category, float width)
{
    namespace skin = w::skin;
    const auto accent = skin::Active() ? skin::P().accent : theme::Accent;
    const auto ink = skin::Active() ? skin::P().text : theme::Text;
    const auto dim = skin::Active() ? skin::P().dim : theme::Muted;
    const float font = ImGui::GetFontSize(), height = std::max(theme::Px(62), font * 2.8F);
    const auto a = ImGui::GetCursorScreenPos();
    const ImVec2 b{ a.x + width, a.y + height };
    const bool pressed = ImGui::InvisibleButton(category.id, { width, height }, ImGuiButtonFlags_EnableNav);
    const bool hot = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(a, b, theme::Backdrop(skin::Active() ? skin::P().field : theme::Surface));
    draw->AddRect(a, b, hot ? accent : skin::Active() ? skin::P().faint : theme::Border);
    const float mid = (a.y + b.y) * 0.5F, x = a.x + theme::Px(52);
    auto* icons = theme::CurrentFonts().body;
    draw->AddText(icons, font, { a.x + theme::Px(16), mid - font / 2 }, accent, category.glyph);
    draw->PushClipRect(a, { b.x - theme::Px(30), b.y }, true);
    draw->AddText({ x, mid - font - theme::Px(2) }, hot ? accent : ink, category.title.c_str());
    draw->AddText({ x, mid + theme::Px(2) }, dim, category.summary.c_str());
    draw->PopClipRect();
    draw->AddText(icons, font, { b.x - theme::Px(24), mid - font / 2 }, accent, icon::Right);
    return pressed;
}

class Page final : public fusionui::Client
{
public:
    void Index()
    {
        std::vector<fusionui::SettingsEntry> entries;
        for (const auto& category : Categories()) {
            for (const auto& row : category.masters) entries.push_back({ row.label, category.title, row.help, category.id });
            for (const auto& group : category.groups)
                for (const auto& row : group.rows)
                    if (Available(row)) entries.push_back({ row.label, category.title, row.help, category.id });
        }
        fusionui::SetSettingsIndex(*this, entries);
    }

    void DrawSettingsNavigation(const fusionui::FrameContext&) override
    {
        if (w::NavigationItem("##overview", i18n::Text("Overview").c_str(), "\xEF\x80\x95", !searching_ && selected_ == 0)) Select(0);
        std::size_t i = 0;
        for (const auto& category : Categories()) {
            ++i;
            if (w::NavigationItem(category.id, category.title.c_str(), category.glyph, !searching_ && selected_ == i)) Select(i);
        }
    }

    void Draw(const fusionui::FrameContext&) override
    {
        theme::SyncColors();
        const auto categories = Categories();
        if (const auto query = fusionui::SettingsSearch(); query != header_) {
            header_ = query;
            searching_ = !query.empty();
            resetScroll_ = true;
        }
        if (const auto jump = fusionui::TakeSettingsJump(*this)) {
            for (std::size_t i = 0; i < categories.size(); ++i)
                if (jump->page == categories[i].id) Select(i + 1);
        }
        if (!ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
            const auto count = categories.size() + 1;
            if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false)) Select((selected_ + 1) % count);
            if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false)) Select((selected_ + count - 1) % count);
        }
        ImGui::SetCursorPos({ theme::Px(24), theme::Px(20) });
        ImGui::BeginChild("teamSettings", { -theme::Px(24), -theme::Px(16) });
        if (std::exchange(resetScroll_, false)) ImGui::SetScrollY(0);
        const auto d = Load();
        if (searching_) {
            w::Title(i18n::Text("Teams"));
            bool found = false;
            for (const auto& category : categories) {
                bool heading = false;
                const auto hit = [&](const Row& row) {
                    if (!Available(row) || !fusionui::SettingsMatches(row.label, row.help)) return;
                    if (!heading) w::Heading(category.title);
                    heading = found = true;
                    DrawRow(d, row);
                };
                std::ranges::for_each(category.masters, hit);
                for (const auto& group : category.groups) std::ranges::for_each(group.rows, hit);
            }
            if (!found) w::Muted(i18n::Text("No matching team settings."));
        } else if (selected_ == 0) {
            Overview();
        } else {
            DrawCategory(d, categories[selected_ - 1]);
        }
        ImGui::EndChild();
    }

private:
    void Select(std::size_t index)
    {
        selected_ = index;
        searching_ = false;
        resetScroll_ = true;
    }

    void Overview()
    {
        w::Title(i18n::Text("Teams"));
        w::Muted(i18n::Text("Your lead companion, Dogmeat and up to sixteen more as one team."));
        ImGui::Dummy({ 0, theme::Px(4) });
        const float width = ImGui::GetContentRegionAvail().x, gap = theme::Px(12);
        const int columns = width > theme::Px(760) ? 2 : 1;
        const float tile = columns == 2 ? (width - gap) / 2 : width;
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, { gap, theme::Px(8) });
        std::size_t i = 0;
        for (const auto& category : Categories()) {
            if (columns == 2 && i % 2) ImGui::SameLine();
            ++i;
            if (Tile(category, tile)) Select(i);
        }
        ImGui::PopStyleVar();
    }

    static void DrawCategory(const Document& d, const Category& category)
    {
        w::Title(category.title);
        for (const auto& row : category.masters) DrawRow(d, row);
        const bool on = On(d, category);
        bool hidden = false;
        for (const auto& group : category.groups) {
            if (!on && !group.independent) {
                hidden = true;
                continue;
            }
            if (std::ranges::none_of(group.rows, Available)) continue;
            w::Heading(group.title);
            for (const auto& row : group.rows)
                if (Available(row)) DrawRow(d, row);
        }
        if (hidden) w::Callout(i18n::Format("{} is off. Switch it on to see all of its settings.", category.masters.front().label), w::Tone::Neutral);
    }

    std::size_t selected_ = 0;
    bool searching_ = false, resetScroll_ = false;
    std::string header_;
};
Page page;
} // namespace

void RegisterPage()
{
    (void)Load();  // writes the shipped TOML on first run
    fusionui::Register(page, { .name = "B21_TeamsSettings", .settings = true, .settingsLabel = "Teams",
                               .settingsIcon = icon::People, .settingsCategory = "Fusion",
                               .settingsReset = [] { Store().Reset(); } });
    page.Index();
}

} // namespace b21teams::settings
