#include "pch.h"
#include "TeamOverlay.h"
#include "HudProvider.h"
#include "StatusHUDCompanions.h"
#include "TeamStatusRules.h"
#include "UiText.h"

#include "fusionhud/TeamLayout.h"
#include "fusionui/FusionUI.h"
#include "fusionui/HudElements.h"
#include "fusionui/Tasks.h"
#include "fusionui/Texture.h"

#include <imgui.h>

#include <algorithm>
#include <climits>
#include <map>
#include <span>

namespace b21teams::teamoverlay {
namespace {
// Stage units, as Fusion HUD's own rows: a name over a health bar, beside the portrait.
constexpr float kText = 180, kGap = 8, kBar = 5, kWeapon = 64;

const FUSIONUI_HudElementsApi* elements{};
FUSIONUI_HudElementId element{};

using PreDisplayFn = void (*)(RE::IMenu*);
PreDisplayFn originalPreDisplay{};

void HudPreDisplay(RE::IMenu* menu)
{
    originalPreDisplay(menu);
    const auto* ui = RE::UI::GetSingleton();
    if (ui && !ui->menuMode && !ui->itemMenuMode.load_unchecked()) hudprovider::PreDisplay();
}

struct Shown {
    std::string name;
    float health{}, rads{};
    bool downed{}, leader{};
    std::string subtitle;
    ImTextureID portrait{};
    int status{};  // statushud::companions::Row::status
    std::shared_ptr<const fusionframework::icons::Icon> weapon;
};

// A run icon fitted into the box (x0, y0)-(x1, y1), centred, one rectangle a run.
void DrawIcon(ImDrawList* list, const fusionframework::icons::Icon& icon, float x0, float y0, float x1, float y1, ImU32 color)
{
    int gx0 = INT_MAX, gy0 = INT_MAX, gx1 = INT_MIN, gy1 = INT_MIN;
    for (const auto& run : icon) {
        gx0 = std::min(gx0, run.x), gx1 = std::max(gx1, run.x + run.length);
        gy0 = std::min(gy0, run.y), gy1 = std::max(gy1, run.y + 1);
    }
    if (gx1 <= gx0 || gy1 <= gy0) return;
    const float unit = std::min((x1 - x0) / static_cast<float>(gx1 - gx0), (y1 - y0) / static_cast<float>(gy1 - gy0));
    const float left = (x0 + x1 - unit * static_cast<float>(gx1 - gx0)) / 2, top = (y0 + y1 - unit * static_cast<float>(gy1 - gy0)) / 2;
    const float alpha = static_cast<float>((color >> IM_COL32_A_SHIFT) & 0xFF) / 255.0F;
    for (const auto& run : icon) {
        const auto a = static_cast<ImU32>(alpha * static_cast<float>(run.alpha) + 0.5F);
        const ImVec2 p{left + unit * static_cast<float>(run.x - gx0), top + unit * static_cast<float>(run.y - gy0)};
        list->AddRectFilled(p, {p.x + unit * static_cast<float>(run.length), p.y + unit}, (color & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT));
    }
}

// A steering wheel: rim, hub and three spokes.
void Wheel(ImDrawList* list, ImVec2 c, float r, ImU32 color)
{
    list->AddCircle(c, r, color, 16, r * 0.3F);
    list->AddCircleFilled(c, r * 0.3F, color);
    for (const float a : {3.1416F, 0.0F, 1.5708F})
        list->AddLine(c, {c.x + std::cos(a) * r, c.y + std::sin(a) * r}, color, r * 0.25F);
}

// Fusion HUD's status icons (TeamStatusIcon), `r` the half width: a cross, a crosshair, the wheel (faded: will drive),
// a seat, pause bars, three dots.
void StatusIcon(ImDrawList* list, ImVec2 c, float r, ImU32 color, teamstatus::Status status)
{
    using enum teamstatus::Status;
    const float u = r / 8;
    const auto at = [&](float x, float y) { return ImVec2{c.x + x * u, c.y + y * u}; };
    switch (status) {
    case Downed:
        list->AddRectFilled(at(-2.5F, -7), at(2.5F, 7), color);
        list->AddRectFilled(at(-7, -2.5F), at(7, 2.5F), color);
        break;
    case Attacking:
        list->AddCircle(c, 5 * u, color, 24, 1.6F * u);
        for (const float s : {-1.0F, 1.0F}) {
            list->AddLine(at(0, 3 * s), at(0, 8 * s), color, 1.6F * u);
            list->AddLine(at(3 * s, 0), at(8 * s, 0), color, 1.6F * u);
        }
        list->AddCircleFilled(c, 1.2F * u, color, 8);
        break;
    case Driving: Wheel(list, c, r * 0.8F, color); break;
    case WillDrive: {
        const auto a = static_cast<float>((color >> IM_COL32_A_SHIFT) & 0xFF) * 0.4F;
        Wheel(list, c, r * 0.8F, (color & ~IM_COL32_A_MASK) | (static_cast<ImU32>(a + 0.5F) << IM_COL32_A_SHIFT));
        break;
    }
    case Riding:
        list->AddRectFilled(at(-6, -7), at(-3, 3), color, u);
        list->AddRectFilled(at(-6, 0), at(6, 3), color, u);
        list->AddRectFilled(at(-1, 3), at(1, 6), color);
        list->AddRectFilled(at(-5, 6), at(5, 7.5F), color);
        break;
    case Holding:
        list->AddRectFilled(at(-5.5F, -6), at(-1.5F, 6), color);
        list->AddRectFilled(at(1.5F, -6), at(5.5F, 6), color);
        break;
    case Busy:
        for (const float x : {-5.0F, 0.0F, 5.0F}) list->AddCircleFilled(at(x, 0), 1.9F * u, color, 12);
        break;
    case Following: break;
    }
}

float PortraitSide(const FUSIONHUD_TeamLook& look) { return look.portrait > 0 ? look.portrait : 56.0F; }
float RowHeight(const FUSIONHUD_TeamLook& look) { return std::max(44.0F, PortraitSide(look) + kGap); }
float Width(const FUSIONHUD_TeamLook& look, float side = PortraitSide({}))
{
    return side + kGap + (look.compact ? kBar + 4 : kText) + (look.weapon ? kGap + kWeapon : 0);
}

// `list`: the background list in game, the editor window's list in a preview.
void DrawRows(ImDrawList* list, std::span<const Shown> rows, const FUSIONHUD_TeamLook& look)
{
    if (rows.empty()) return;
    const auto grid = fusionhud::teamlayout::Fit(rows.size(), 1080 - 110 - 90, PortraitSide(look), kGap, 44);
    const float side = grid.side, stride = Width(look, side) + kGap;
    const float width = stride * static_cast<float>(grid.columns) - kGap, height = grid.pitch * static_cast<float>(grid.rows);
    FUSIONUI_HudPlacement at{.size = sizeof(at)};
    if (!elements->place(element, width, height, &at)) return;
    const float s = at.scale;
    const float rounding = look.shape == 2 ? side * s / 2 : look.shape == 1 ? side * s * 0.15F : 0.0F;
    const auto fade = [&](ImU32 color) {
        const auto a = static_cast<float>((color >> IM_COL32_A_SHIFT) & 0xFF) * at.alpha;
        return (color & ~IM_COL32_A_MASK) | (static_cast<ImU32>(a + 0.5F) << IM_COL32_A_SHIFT);
    };
    const ImU32 warning = fade(IM_COL32(230, 70, 50, 255)), track = fade(IM_COL32(0, 0, 0, 150));
    auto* font = ImGui::GetFont();
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto& row = rows[i];
        const auto ink = row.downed ? warning : at.color;
        const ImVec2 p0{at.x + grid.Column(i) * stride * s, at.y + (height - grid.pitch - grid.AboveBottom(i)) * s};
        const ImVec2 p1{p0.x + side * s, p0.y + side * s};
        if (look.background) list->AddRectFilled(p0, p1, fade(IM_COL32(128, 128, 128, static_cast<int>(90 * look.backgroundOpacity + 0.5F))), rounding);
        if (row.portrait) list->AddImageRounded(row.portrait, p0, p1, {0, 0}, {1, 1}, fade(IM_COL32_WHITE), rounding);
        else list->AddRectFilled(p0, p1, track, rounding);
        if (look.border) list->AddRect(p0, p1, ink, rounding, 0, 1.5F * s);
        if (row.leader) list->AddCircleFilled({p0.x + 6 * s, p0.y + 6 * s}, 4 * s, ink);
        if (row.status) {
            // On the portrait's corner: a dark disc keeps it readable over the picture.
            list->AddCircleFilled({p0.x + 8 * s, p1.y - 8 * s}, 9 * s, fade(IM_COL32(0, 0, 0, 190)));
            StatusIcon(list, {p0.x + 8 * s, p1.y - 8 * s}, 6 * s, ink, static_cast<teamstatus::Status>(row.status));
        }
        const float tx = p1.x + kGap * s;
        if (look.weapon && row.weapon) {
            const float wx = tx + ((look.compact ? kBar + 4 : kText) + kGap) * s, cy = (p0.y + p1.y) / 2;
            DrawIcon(list, *row.weapon, wx, cy - 12 * s, wx + kWeapon * s, cy + 12 * s, ink);
        }
        if (look.compact) {
            list->AddRectFilled({tx, p0.y}, {tx + kBar * s, p1.y}, track);
            list->AddRectFilled({tx, p1.y - side * s * row.health}, {tx + kBar * s, p1.y}, ink);
            continue;
        }
        if (grid.columns > 1) list->PushClipRect({tx, p0.y}, {tx + kText * s, p0.y + grid.pitch * s}, true);
        list->AddText(font, 16 * s, {tx, p0.y}, ink, row.name.c_str());
        const float barY = p0.y + 21 * s, barX1 = tx + (kText - 10) * s;
        list->AddRectFilled({tx, barY}, {barX1, barY + kBar * s}, track);
        list->AddRectFilled({tx, barY}, {tx + (barX1 - tx) * std::clamp(row.health, 0.0F, 1.0F), barY + kBar * s}, ink);
        if (row.rads > 0) list->AddRectFilled({barX1 - (barX1 - tx) * std::clamp(row.rads, 0.0F, 1.0F), barY}, {barX1, barY + kBar * s}, warning);
        if (!row.subtitle.empty()) list->AddText(font, 12 * s, {tx, barY + 8 * s}, ink, row.subtitle.c_str());
        if (grid.columns > 1) list->PopClipRect();
    }
}

class Rows final : public fusionui::Client {
public:
    void Draw(const fusionui::FrameContext& frame) override
    {
        hudprovider::Advance();
        if (!hudprovider::Enabled()) return;
        const auto members = statushud::companions::Rows();
        std::vector<Shown> rows;
        std::map<std::uint32_t, Portrait> kept;
        for (const auto& member : members) {
            Shown row{member.name, member.health, member.rads, member.downed, member.leader, member.subtitle};
            row.status = member.status;
            row.weapon = member.weapon;
            if (member.portrait && frame.d3d) {
                auto& portrait = portraits_[member.id];
                if (!portrait.texture || portrait.revision != member.revision) {
                    portrait.texture.Release();
                    if (auto texture = fusionui::CreateRgbaTexture(frame.d3d, statushud::companions::kPortraitSide,
                                                                   statushud::companions::kPortraitSide, member.portrait.get()))
                        portrait.texture = *texture;
                    portrait.revision = member.revision;
                }
                row.portrait = portrait.texture.Id();
                kept[member.id] = std::move(portrait);
                portraits_.erase(member.id);
            }
            rows.push_back(std::move(row));
        }
        for (auto& [id, portrait] : portraits_) portrait.texture.Release();
        portraits_ = std::move(kept);
        DrawRows(ImGui::GetBackgroundDrawList(), rows, hudprovider::Look());
    }

    void OnDeviceLost() override
    {
        for (auto& [id, portrait] : portraits_) portrait.texture = {};
        portraits_.clear();
    }

private:
    struct Portrait {
        fusionui::Texture texture;
        std::uint64_t revision{};
    };
    std::map<std::uint32_t, Portrait> portraits_;
};
Rows rows;

void Preview(void*, FUSIONUI_HudElementId)
{
    const std::string lead = i18n::Text("Lead companion"), member = i18n::Text("Companion");
    const Shown sample[]{{lead, 0.8F, 0.1F, false, true, {}, {}}, {member, 0.55F, 0, false, false, {}, {}}};
    DrawRows(ImGui::GetWindowDrawList(), sample, hudprovider::Look());
}
}

void Register()
{
    elements = FUSIONUI_HudElements();
    if (!elements) return;
    const std::string label = i18n::Text("Team rows");
    const FUSIONUI_HudElementDesc desc{
        .size = sizeof(desc),
        .id = "B21_Teams.TeamRows",
        .label = label.c_str(),
        // Over the FO4 health bar, bottom left, as Fusion HUD's rows.
        .box = {.anchor = FUSIONUI_HUD_ANCHOR_BOTTOM_LEFT, .x = 60, .y = -110, .width = Width({}), .height = RowHeight({}) * 3},
        .preview = &Preview,
    };
    element = elements->add(&desc);
    if (!element) return;
    REL::Relocation<std::uintptr_t> table{RE::VTABLE::HUDMenu[0]};
    originalPreDisplay = reinterpret_cast<PreDisplayFn>(reinterpret_cast<const std::uintptr_t*>(table.address())[5]);
    table.write_vfunc(5, &HudPreDisplay);
    fusionui::QueueGameTask([] {
        fusionui::Register(rows, {.name = "B21_TeamsRows", .modal = false, .padPointer = false});
        fusionui::Open(rows);
    });
}

bool CanMove() { return element && FUSIONUI_HUD_ELEMENTS_HAS(elements, move); }

void Move()
{
    if (CanMove()) elements->move(element);
}
}
