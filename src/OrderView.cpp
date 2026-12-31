#include "OrderView.h"
#include "UiText.h"

#include "fusionui/GameStyle.h"
#include "fusionui/fo76/Theme.h"
#include "styles/Frames.h"

#include <algorithm>
#include <array>

namespace b21teams::orders {
namespace {
namespace fo4 = fusionui::fo4;
namespace theme = fusionui::fo76::theme;
namespace frames = fusionui::styles::frames;
namespace draw = fusionui::styles::hudDraw;
namespace controls = fusionui::styles::controls;
using controls::Rect;

// Two boxes side by side on the 720-line stage, as B21_Vehicles' menus: the orders, then the heading's lines.
constexpr float kEdge = 40, kTop = 70, kBottom = 620, kListW = 420, kLinesW = 520, kGap = 20;
constexpr float kInset = 14, kRowsTop = 6, kFoot = 16, kPitch = 34, kRowH = 30, kText = 20, kLine = 17;
constexpr float kLinePitch = 30, kLinePitchMin = 20;

float Chrome() { return (frames::ClassicFrame() ? 26.0F : 52.0F) + kRowsTop + kFoot; }

bool MouseMoved()
{
    const auto& io = ImGui::GetIO();
    return io.MouseDelta.x != 0.0F || io.MouseDelta.y != 0.0F;
}
}

void ApplyStyle()
{
    namespace modern = fusionui::modern::theme;
    const auto style = fusionui::gamestyle::Current();
    theme::SetScheme(style.family == modern::Family::Fallout76 ? style.scheme : theme::ColorScheme::Hud);
    theme::SetHighlight(style.highlight);
    fusionui::gamestyle::SetLondonType(style.london);
    modern::SetAppearanceClient("B21_TeamsOrders", {.family = style.family});
    if (auto appearance = modern::CurrentAppearance(); appearance.family != style.family) {
        appearance.family = style.family;
        modern::SetAppearance(appearance, false);
    }
}

int OrderView::Draw()
{
    fo4::BeginMenu("##teams-orders", 0.52F, fo4::kFo4Stage);
    const auto nav = fo4::ReadNav();
    const bool back = nav.cancel || ImGui::IsMouseClicked(ImGuiMouseButton_Right);
    const bool ready = armed;
    if (!armed && !nav.accept && !back && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) armed = true;
    const ImU32 ink = theme::MenuInk();

    list.SetVisibleRows(std::max(1, static_cast<int>((kBottom - kTop - Chrome()) / kPitch)));
    list.SetCount(static_cast<int>(items.size()));
    if (nav.dy != 0) list.Move(nav.dy, true);
    const bool scrolled = list.Wheel(ImGui::GetIO().MouseWheel);
    const float rows = static_cast<float>(std::max(1, list.Last() - list.First())) * kPitch;
    const float top = frames::TitledPanel(kEdge, kTop, kListW, Chrome() + rows, title, ink, true) + kRowsTop;
    int clicked = -1;
    for (int i = list.First(); i < list.Last(); ++i) {
        const auto& item = items[static_cast<std::size_t>(i)];
        const Rect box{kEdge + kInset, top + static_cast<float>(i - list.First()) * kPitch, kListW - 2 * kInset, kRowH};
        if (controls::Hover(box)) {
            if (scrolled || MouseMoved()) list.Select(i);
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) clicked = i;
        }
        const bool selected = i == list.Selected();
        if (selected) frames::Highlight(box, ink);
        const ImU32 text = selected ? frames::OnHighlight(ink) : ink;
        // The current choice (formation, affinity mode), marked as FO4 marks equipped items.
        if (item.equipped) draw::Box(box.x + 8, box.y + box.height / 2 - 4, 8, 8, text);
        draw::Text(box.x + 24, draw::TextTop(box.y, box.height, kText, false), kText, item.name, text, fo4::Align::Left, false, box.width - 36);
    }
    const float mid = kEdge + kListW / 2, bottom = top + rows + 4;
    if (list.First() > 0) fo4::Canvas()->AddTriangleFilled(draw::At(mid - 6, top), draw::At(mid + 6, top), draw::At(mid, top - 6), ink);
    if (list.Last() < list.Count()) fo4::Canvas()->AddTriangleFilled(draw::At(mid - 6, bottom), draw::At(mid, bottom + 6), draw::At(mid + 6, bottom), ink);

    const float count = std::max(1.0F, static_cast<float>(lines.size()));
    const float pitch = std::clamp((kBottom - kTop - Chrome()) / count, kLinePitchMin, kLinePitch);
    const float x = kEdge + kListW + kGap;
    float y = frames::TitledPanel(x, kTop, kLinesW, Chrome() + pitch * count, heading, ink, true) + kRowsTop;
    const float left = x + kInset, width = kLinesW - 2 * kInset;
    for (const auto& [label, value] : lines) {
        draw::Box(left, y + 1, width, pitch - 2, draw::Fade(ink, 0.08F));
        const float textY = draw::TextTop(y, pitch, kLine, false);
        const float valueW = value.empty() ? 0.0F : std::min(width / 2, draw::TextWidth(kLine, value, false));
        draw::Text(left + 12, textY, kLine, label, ink, fo4::Align::Left, false, width - 24 - (valueW > 0 ? valueW + 16 : 0.0F));
        draw::Text(left + width - 12, textY, kLine, value, ink, fo4::Align::Right, false, width / 2);
        y += pitch;
    }

    const auto accept = i18n::Text("Select"), close = i18n::Text("Back");
    const std::array<fo4::Hint, 2> hints{{{FUSIONUI_PAD_A, fo4::AcceptKeyName(), accept.c_str()},
                                          {FUSIONUI_PAD_B, "Esc", close.c_str()}}};
    const int hint = controls::ScreenHints(hints, ink);
    frames::MenuPlate(i18n::Text("Team"));
    fo4::EndMenu();
    if (!ready) return -1;
    if (back || hint == 1) return -2;
    if (hint == 0 || nav.accept) return list.Selected();
    return clicked;
}
}
