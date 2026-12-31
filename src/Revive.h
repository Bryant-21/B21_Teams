#pragma once

namespace b21teams::revive {
bool Downed(RE::Actor& actor);
bool CanHelp(RE::Actor& actor);
void Bind(RE::BSScript::IVirtualMachine* vm);
void Update();
void Clear();
}
