#pragma once

#include <cstdint>
#include <vector>

namespace b21teams::parked {
void Install();
void ApplyText();
void Bind(RE::BSScript::IVirtualMachine* vm);
void Update();
void Clear();
// Team orders > Find team members: marks everyone waiting or sent home right now, or takes the marks away.
bool Finding();
bool AnyToFind();
void ToggleFind();
// Any thread: members sent home that are still there.
std::vector<std::uint32_t> SentHome();
}
