#pragma once

#include "CompanionIconRules.h"
#include "CompanionPortraitRules.h"
#include "fusionframework/icons/Raster.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace b21teams::statushud::companions {
inline constexpr int kPortraitSide = 128;

// A team row for the native HUD; `portrait` is kPortraitSide square RGBA, null while none is rendered.
struct Row {
    std::uint32_t id{};
    std::string name, subtitle;
    float health{}, rads{};
    bool downed{}, leader{};
    int level{-1};
    bool levelUp{};
    bool speaking{};
    int drive{};  // 0 none, 1 told to drive, 2 driving (FUSIONHUD_TeamRow::vehicle)
    int status{};  // teamstatus::Status, held steady (FUSIONHUD_TeamRow::status); 0 while the icons are off
    std::shared_ptr<const fusionframework::icons::Icon> weapon;  // on the list grid; null: none or not sampled
    std::shared_ptr<const std::uint8_t[]> portrait;
    std::uint64_t revision{};
    float ap{-1};                      // 0..1 of max; < 0 hidden (FUSIONHUD_TeamRow::ap)
    int stimpaks{-1}, grenades{-1};    // carried; < 0 hidden
};

// `speaking`: mark members whose voice line is playing (TESObjectREFR::IsTalking).
// `weapons`: sample each member's held weapon picture (Row::weapon), for the rows B21_Teams draws itself.
// `statuses`: each member's status icon (Row::status). `cse`: Companion Status Enhanced's icons (icons::For).
// `ap`, `stimpaks`, `grenades`: fill those Row fields.
void Sample(bool enabled, bool portraits, portraitstyle::Look look, portraitstyle::Framing framing, bool faceCamera, icons::Source source, bool speaking,
            bool weapons, bool statuses, bool cse, bool ap, bool stimpaks, bool grenades);
// Any thread.
std::vector<Row> Rows();
// Draws at most one queued portrait offscreen; HUDMenu's PreDisplay, outside menus.
void RenderQueued();
// Any thread: a row after the members' for something that is no actor (api setGuest); `rgba` kPortraitSide square, null keeps the last.
void SetGuest(std::uint32_t id, std::string name, float health, const std::uint8_t* rgba);
void RemoveGuest(std::uint32_t id);
// Any thread: copies the styled portrait of `id` into `rgba` (kPortraitSide square, may be null); its revision, 0 for none.
std::uint64_t Portrait(std::uint32_t id, std::uint8_t* rgba);
void Clear();
}
