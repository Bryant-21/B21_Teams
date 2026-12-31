#pragma once

#define WIN32_LEAN_AND_MEAN

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

#include <F4SE/F4SE.h>
#include <RE/Fallout.h>
#include "fusionframework/PapyrusCompat.h"

// CommonLib gives RE::Actor no TYPE_ID, so it inherits ObjectReference's and the VM rejects natives whose scripts
// declare Actor ("does not match existing signature").
namespace RE::BSScript {
template <>
[[nodiscard]] constexpr std::uint32_t GetVMTypeID<Actor>() noexcept { return static_cast<std::uint32_t>(ENUM_TYPE_ID::kActor); }
}

#include <REL/Relocation.h>
#include <spdlog/spdlog.h>

#include <Windows.h>
#include "fusionframework/FormLookup.h"
#include "fusionui/fo4/MenuRefs.h"

namespace b21teams {
namespace forms = ::fusionframework::forms;
namespace menurefs = ::fusionui::fo4::menurefs;
namespace papyrus = ::fusionframework::papyrus;
}
