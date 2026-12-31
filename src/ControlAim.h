#pragma once

namespace RE {
class Actor;
class NiAVObject;
}

namespace b21teams::control {
bool InstallAim();
// Points the driven member's gun and shots at whatever is under the crosshair of `camera`.
void UpdateAim(RE::Actor& member, const RE::NiAVObject& camera);
void ReadyGun(RE::Actor& member, float delta);
void ClearAim();
}
