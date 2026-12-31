#pragma once

namespace RE {
class Actor;
class NiAVObject;
}

namespace b21teams::control {
bool InstallArms();
// While a member is driven in first person the player's own first-person arms hold a copy of the member's weapon.
void MirrorWeapon(RE::Actor& member);
void PlaceArms(const RE::NiAVObject& camera);
void HideArms();
}
