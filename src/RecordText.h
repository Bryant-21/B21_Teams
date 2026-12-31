#pragma once

#include "UiText.h"

// The TEAM prompt and menu in the player's language: B21_Teams.esp itself holds only the English.
namespace b21teams::recordtext {
// The engine can reorder perk entries. OnEntryRun uses the EPFB ID.
inline void TranslatePrompt(auto& choice)
{
    if (choice.id == 0) choice.label = i18n::Text("TEAM");
    else if (choice.id == 1) choice.label = i18n::Text("HELP UP");
}

// kGameDataReady, after the translation table is loaded.
void Install();
// Again at every load, for a language changed in Fusion Settings.
void Apply();
}
