#include "pch.h"
#include "CompanionIcons.h"
#include "CseIconRules.h"
#include "SwfRaster.h"

#include <array>
#include <chrono>
#include <map>

namespace b21teams::icons {
namespace {
// Through the game's file system: loose files over archives, Mod Organizer 2's virtual Data, the Portraits Overhaul
// over the base mod's BA2.
std::vector<std::uint8_t> ReadGameFile(const std::string& path)
{
    std::vector<std::uint8_t> bytes;
    RE::BSResourceNiBinaryStream stream(path.c_str());
    if (!stream) return bytes;
    for (std::array<std::uint8_t, 65536> chunk{};;) {
        const auto read = stream.DoRead(chunk.data(), chunk.size());
        if (read == 0) break;
        bytes.insert(bytes.end(), chunk.data(), chunk.data() + read);
    }
    return bytes;
}

std::shared_ptr<const Pixels> Convert(const std::string& key)
{
    const auto file = ReadGameFile("Interface\\CompanionStatusEnhanced\\" + key + ".swf");
    if (file.empty()) return nullptr;
    const auto start = std::chrono::steady_clock::now();
    const auto movie = swfraster::Uncompressed(file);
    const auto pixels = movie ? swfraster::Render(*movie, kSide) : std::nullopt;
    if (!pixels || pixels->size() != Pixels{}.size()) {
        spdlog::warn("companion icons: could not convert Companion Status Enhanced's {}.swf", key);
        return nullptr;
    }
    auto icon = std::make_shared<Pixels>();
    std::ranges::copy(*pixels, icon->begin());
    spdlog::info("companion icons: {}.swf from Companion Status Enhanced ({:.0f} ms)", key,
                 std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    return icon;
}
}

std::shared_ptr<const Pixels> CseFor(RE::Actor& actor)
{
    static const auto names = [] {
        const auto text = ReadGameFile("Interface\\Config\\CompanionStatusEnhanced\\name_map.ini");
        return cseicons::ParseNameMap({reinterpret_cast<const char*>(text.data()), text.size()});
    }();
    static std::map<std::string, std::shared_ptr<const Pixels>> converted;  // by lower-case key; null: no such file
    const auto* npc = actor.GetNPC();
    if (npc && (npc->formID >> 24) == 0xFF) npc = npc->GetRootFaceNPC();
    const auto* plugin = npc ? npc->GetFile(0) : nullptr;
    for (const auto& key : cseicons::Candidates(actor.GetDisplayFullName(), plugin ? std::string_view(plugin->filename) : "", names)) {
        auto [held, added] = converted.try_emplace(Lower(key));
        if (added) held->second = Convert(key);
        if (held->second) return held->second;
    }
    return nullptr;
}
}
