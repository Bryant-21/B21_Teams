#pragma once
#include "fusionhud/Abi.h"

// Fusion HUD provider "B21_Teams": team rows with portraits, and members coloured as teammates.
namespace b21teams::hudprovider {
// Call at kGameDataReady.
void Register();
// Call at kPreLoadGame / kNewGame: drops the old game's rows and portraits.
void BeforeLoad();

// For the rows B21_Teams draws itself while Fusion HUD is not installed (TeamOverlay.cpp). Any thread.
bool Enabled();
FUSIONHUD_TeamLook Look();
// Samples the roster at most twice a second, on the task thread.
void Advance();
// HUDMenu's PreDisplay, outside menus: renders one queued portrait.
void PreDisplay();
}
