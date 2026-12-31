#pragma once
#include "CompanionIconRules.h"

#include <array>
#include <memory>

namespace RE { class Actor; }

namespace b21teams::icons {
inline constexpr int kSide = 128;
using Pixels = std::array<unsigned char, kSide * kSide * 4>;

// The icon `source` gives this team member, kSide square straight-alpha RGBA; null means the rendered portrait.
// `cse`: Companion Status Enhanced's icon for them ranks below a Custom list entry and above everything else.
// Main thread. Lists and images are re-read when they change; a new random pick is written to the ledger.
std::shared_ptr<const Pixels> For(RE::Actor& actor, Source source, bool cse);
// Companion Status Enhanced's icon for this member, converted from the installed SWF once; null: none installed.
std::shared_ptr<const Pixels> CseFor(RE::Actor& actor);
// Adds a team member to B21_Teams_Icons_Generated_DoNotEdit.json, a ready list for players to copy. Main thread.
void Note(RE::Actor& actor);
// Whether the list that ships with the mod has entries. Any thread; read once.
bool HasCurated();
}
