#pragma once

namespace b21teams::control {
RE::NiPointer<RE::Actor> Actor();
void AfterMenu(RE::Actor& actor);
void SwitchPressed();
void HoldPressed();
void ToggleView();
bool Active();
bool LookingAtPlayer();
void Install();
void Stop();
}
