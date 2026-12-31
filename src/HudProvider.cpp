#include "pch.h"
#include "HudProvider.h"
#include "CompanionPortraitRules.h"
#include "MemberStatus.h"
#include "Settings.h"
#include "UiText.h"
#include "StatusHUDCompanions.h"
#include "TeamOverlay.h"
#include "TeamRoster.h"

#include "fusionhud/Provider.h"
#include "fusionui/Tasks.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <string_view>
#include <vector>

namespace b21teams::hudprovider {
namespace {
using Clock = std::chrono::steady_clock;
const FUSIONHUD_Api* host{};
std::atomic_bool enabled{true};
std::atomic_bool queued{};
std::mutex lookMutex;
FUSIONHUD_TeamLook look{sizeof(FUSIONHUD_TeamLook), 56.0F, 1, 1, 1, 1, 0, 1, 1.0F, 0};

struct TabMember {
    std::uint32_t id;
    std::string name;
    memberstatus::Lines lines;
};
std::atomic<std::shared_ptr<const std::vector<TabMember>>> tabMembers;

// The Pip-Boy polls on the UI thread even when the team overlay is off.
void RequestTab()
{
    static Clock::time_point next{};
    const auto now = Clock::now();
    if (now < next) return;
    next = now + std::chrono::milliseconds(500);
    if (const auto* tasks = F4SE::GetTaskInterface()) tasks->AddTask([] {
        auto snapshot = std::make_shared<std::vector<TabMember>>();
        for (const auto& member : team::Members()) {
            auto* actor = RE::TESForm::GetFormByID<RE::Actor>(member.formID);
            if (!actor) continue;
            const auto* name = actor->GetDisplayFullName();
            snapshot->push_back({member.formID, name ? name : "", memberstatus::Snapshot(*actor)});
        }
        tabMembers.store(std::move(snapshot));
    });
}

void TeamTab(std::uint32_t selected, FUSIONHUD_PipboyTabSink* sink)
{
    RequestTab();
    const auto members = tabMembers.load();
    const auto line = [sink](const std::string& label, const char* value = nullptr) {
        const FUSIONHUD_PipboyTabLine item{sizeof(item), label.c_str(), -1.0F, -1.0F, value};
        sink->line(sink->host, &item);
    };
    if (!members || members->empty()) {
        line(members ? i18n::Text("No team members") : i18n::Text("Loading..."));
        return;
    }
    const auto* shown = &members->front();
    for (const auto& member : *members) {
        const FUSIONHUD_PipboyTabRow row{sizeof(row), member.id, member.name.c_str()};
        sink->row(sink->host, &row);
        if (member.id == selected) shown = &member;
    }
    for (const auto& [label, value] : shown->lines) line(label, value.c_str());
}

void Sample()
{
    const auto ini = settings::Load();
    enabled = ini.GetBool("HUD", "bCompanionHUD", true);
    const bool portraits = ini.GetBool("HUD", "bCompanionPortraits", true);
    const portraitstyle::Look style{portraitstyle::ParseStyle(ini.GetString("HUD", "sCompanionPortraitStyle", "realistic")),
                                    portraitstyle::ParseShape(ini.GetString("HUD", "sCompanionPortraitShape", "rounded"))};
    const auto framing = portraitstyle::ParseFraming(ini.GetString("HUD", "sCompanionPortraitFraming", "headshot"));
    {
        std::scoped_lock lock(lookMutex);
        look.portrait = 56.0F * static_cast<float>(std::clamp(static_cast<int>(ini.GetInt("HUD", "iCompanionPortraitSize", 100)), 50, 200)) / 100.0F;
        look.shape = style.shape == portraitstyle::Shape::Circle ? 2 : style.shape == portraitstyle::Shape::Rounded ? 1 : 0;
        look.background = static_cast<int32_t>(portraitstyle::ParseBackground(ini.GetString("HUD", "sCompanionPortraitBackground", "grey")));
        look.backgroundOpacity = static_cast<float>(std::clamp(static_cast<int>(ini.GetInt("HUD", "iCompanionPortraitBackgroundOpacity", 100)), 0, 100)) / 100.0F;
        look.border = !ini.GetBool("HUD", "bCompanionPortraitBorder", true) ? 0 : ini.GetBool("HUD", "bCompanionPortraitSoftBorder", false) ? 2 : 1;
        look.tint = portraitstyle::HudColoured(style.style);
        look.shadow = ini.GetBool("HUD", "bCompanionPortraitShadow", true);
        look.compact = ini.GetBool("HUD", "bCompanionCompactHUD", false);
        look.weapon = ini.GetBool("HUD", "bCompanionWeaponIcon", true);
    }
    statushud::companions::Sample(enabled, portraits, style, framing, ini.GetBool("HUD", "bCompanionPortraitFaceCamera", false),
                                  icons::ParseSource(ini.GetString("HUD", "sCompanionPortraitSource", "rendered")),
                                  ini.GetBool("HUD", "bCompanionSpeakingIcon", false),
                                  !host && ini.GetBool("HUD", "bCompanionWeaponIcon", true),
                                  ini.GetBool("HUD", "bCompanionStatusIcons", true),
                                  ini.GetBool("HUD", "bCompanionCSEIcons", true),
                                  ini.GetBool("HUD", "bCompanionAPBar", false), ini.GetBool("HUD", "bCompanionStimpakCount", false),
                                  ini.GetBool("HUD", "bCompanionGrenadeCount", false));
}

void TeamActor(const void* actor, FUSIONHUD_Actor* out)
{
    if (const auto* member = static_cast<const RE::Actor*>(actor); member && team::IsMember(member->formID))
        fusionhud::Claim(out, FUSIONHUD_ACTOR_TEAMMATE, &FUSIONHUD_Actor::teammate, 1);
}

// The roster samples twice a second on the task thread, as the HUD's own presentation pass does.
void TeamAdvance()
{
    static Clock::time_point next{};
    const auto now = Clock::now();
    if (now < next || queued.exchange(true)) return;
    next = now + std::chrono::milliseconds(500);
    fusionui::QueueGameTask([] {
        Sample();
        queued = false;
    });
}

void TeamRows(FUSIONHUD_TeamSink* sink)
{
    if (!enabled) return;
    const auto rows = statushud::companions::Rows();
    {
        std::scoped_lock lock(lookMutex);
        sink->look(sink->host, &look);
    }
    for (const auto& row : rows) {
        const FUSIONHUD_TeamRow c{sizeof(FUSIONHUD_TeamRow), row.id, row.name.c_str(), row.subtitle.c_str(), row.health, row.rads,
                                  row.downed, row.leader, row.level, row.levelUp, row.portrait.get(),
                                  static_cast<uint32_t>(statushud::companions::kPortraitSide), row.revision,
                                  row.speaking ? 2 : 0, 0, row.drive, 0, row.status, 0, row.ap, row.stimpaks, row.grenades};
        sink->add(sink->host, &c);
    }
}
}

void Register()
{
    host = fusionhud::FindHost();
    if (!host) {
        spdlog::info("Fusion HUD (FusionHUD.dll) is not loaded: B21_Teams draws the team rows itself");
        teamoverlay::Register();
        return;
    }
    FUSIONHUD_Provider provider{};
    provider.size = sizeof(provider);
    provider.name = "B21_Teams";
    provider.priority = 100;
    provider.actor = [](void*, const void* actor, FUSIONHUD_Actor* out) { TeamActor(actor, out); };
    provider.advance = [](void*, const FUSIONHUD_Tick*, FUSIONHUD_Overlays*) { TeamAdvance(); };
    provider.preDisplay = [](void*) {
        if (enabled) statushud::companions::RenderQueued();
    };
    provider.team = [](void*, FUSIONHUD_TeamSink* sink) { TeamRows(sink); };
    provider.pipboyTabs = [](void*, FUSIONHUD_PipboyTabListSink* sink) {
        RequestTab();
        const auto title = i18n::Text("TEAM");
        const FUSIONHUD_PipboyTab tab{sizeof(tab), "team", title.c_str(), FUSIONHUD_PIPBOY_TAB_STAT};
        sink->add(sink->host, &tab);
    };
    provider.pipboyTab = [](void*, const char* tab, std::uint32_t selected, FUSIONHUD_PipboyTabSink* sink) {
        if (tab && std::string_view{tab} == "team") TeamTab(selected, sink);
    };
    if (host->registerProvider(&provider)) spdlog::info("Fusion HUD: B21_Teams provider registered");
    else spdlog::error("Fusion HUD refused the B21_Teams provider");
}

void BeforeLoad()
{
    tabMembers.store(nullptr);
    statushud::companions::Clear();
}

bool Enabled() { return enabled; }

FUSIONHUD_TeamLook Look()
{
    std::scoped_lock lock(lookMutex);
    return look;
}

void Advance() { TeamAdvance(); }

void PreDisplay()
{
    if (enabled) statushud::companions::RenderQueued();
}
}
