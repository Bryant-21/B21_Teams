#pragma once

#include "AffinityRules.h"

#include <cstdint>
#include <optional>

// Per-member affinity modes ([Companions] sAffinityMode is the team default).
namespace b21teams::affinity {
void Install();
// For vanilla's Message.Show: the message to show instead of `message`, or null to hide it.
RE::BGSMessage* Shown(RE::BSScript::IVirtualMachine* vm, std::uint32_t stackID, RE::BGSMessage* message);
std::optional<Mode> Own(std::uint32_t actor);
// nullopt: back to the team default.
void Choose(std::uint32_t actor, std::optional<Mode> mode);
Mode TeamDefault();
void Save(const F4SE::SerializationInterface* serial);
bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length);
void Revert();
}
