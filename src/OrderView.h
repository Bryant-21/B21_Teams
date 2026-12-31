#pragma once

#include "MemberStatus.h"
#include "fusionui/fo4/Style.h"

namespace b21teams::orders {
// The player's Fusion style and colours (FusionUI.toml [Style]): the theme stores are process-wide, so set before each frame.
void ApplyStyle();

struct OrderView {
    std::string title, heading;
    std::vector<fusionui::fo4::Item> items;
    memberstatus::Lines lines;
    fusionui::fo4::ListModel list;
    bool armed{};

    int Draw();
};
}
