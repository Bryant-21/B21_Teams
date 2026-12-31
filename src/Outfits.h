#pragma once

#include <cstdint>

namespace b21teams::outfits {
void Bind(RE::BSScript::IVirtualMachine* vm);
void Update();
void Clear();
void Order(RE::Actor& actor, int kind, bool group = false);
bool HideHelmet(RE::Actor& actor);
void Save(const F4SE::SerializationInterface* serial);
bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length);
void Revert();
}
