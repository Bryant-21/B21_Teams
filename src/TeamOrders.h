#pragma once

namespace b21teams::orders {
void Bind(RE::BSScript::IVirtualMachine* vm);
void Install();
void Clear();
// The player entered (true) or left power armor: light members follow, with no notice when none can.
void SyncArmor(bool enter);
}
