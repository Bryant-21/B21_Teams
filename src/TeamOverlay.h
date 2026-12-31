#pragma once

// The team rows B21_Teams draws itself when Fusion HUD is not installed: a Fusion Framework HUD element the player
// moves from the settings page (FUSIONUI_HudElementsApi::move).
namespace b21teams::teamoverlay {
// At kGameDataReady, only without Fusion HUD.
void Register();
// The settings page's "Move team rows" button: false when this Fusion Framework can't move elements, or with Fusion HUD.
bool CanMove();
void Move();
}
