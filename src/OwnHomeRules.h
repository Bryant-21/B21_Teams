#pragma once

#include <cstdint>
#include <string_view>

namespace b21teams::ownhome {
struct Form {
    std::uint32_t id;
    std::string_view plugin;
};
struct Known {
    Form companion, home;
};

// HomeLocation as each companion's record has it. The game overwrites it with the settlement they are sent to, so a
// save made after that no longer says where they came from.
inline constexpr Known kKnown[]{
    {{0x002F1E, "Fallout4.esm"}, {0x003962, "Fallout4.esm"}},          // Piper: Publick Occurrences
    {{0x002F24, "Fallout4.esm"}, {0x003979, "Fallout4.esm"}},          // Nick Valentine: his agency
    {{0x0179FF, "Fallout4.esm"}, {0x01F229, "Fallout4.esm"}},          // Codsworth: the player's house
    {{0x019FD9, "Fallout4.esm"}, {0x01F228, "Fallout4.esm"}},          // Preston Garvey: Sanctuary Hills
    {{0x01D15C, "Fallout4.esm"}, {0x024FAB, "Fallout4.esm"}},          // Dogmeat: Red Rocket Truck Stop
    {{0x022613, "Fallout4.esm"}, {0x02260F, "Fallout4.esm"}},          // Hancock: Old State House
    {{0x02740E, "Fallout4.esm"}, {0x022610, "Fallout4.esm"}},          // MacCready: Goodneighbor
    {{0x027682, "Fallout4.esm"}, {0x01DAF7, "Fallout4.esm"}},          // Strong: Trinity Tower
    {{0x027683, "Fallout4.esm"}, {0x076A38, "Fallout4.esm"}},          // Danse: the Prydwen
    {{0x027686, "Fallout4.esm"}, {0x02BE8D, "Fallout4.esm"}},          // Curie: Vault 81
    {{0x045AC9, "Fallout4.esm"}, {0x0482C2, "Fallout4.esm"}},          // Deacon: Railroad HQ
    {{0x079249, "Fallout4.esm"}, {0x01905B, "Fallout4.esm"}},          // Cait: the Combat Zone
    {{0x0BBEE6, "Fallout4.esm"}, {0x1BBC22, "Fallout4.esm"}},          // X6-88: the Institute's SRB
    {{0x00FD5A, "DLCRobot.esm"}, {0x024FAB, "Fallout4.esm"}},          // Ada: Red Rocket Truck Stop
    {{0x006E5B, "DLCCoast.esm"}, {0x020649, "DLCCoast.esm"}},          // Old Longfellow: his cabin
    {{0x00881D, "DLCNukaWorld.esm"}, {0x01FCEC, "DLCNukaWorld.esm"}},  // Porter Gage: Nuka-Town USA
};

// `current` is HomeLocation now; `known` and `seen` are the original, from kKnown and from before a settlement replaced it.
template <class Location>
constexpr Location* Original(Location* current, bool settlement, Location* known, Location* seen)
{
    // Robots built at a workbench have no home of their own.
    if (!current || !settlement) return current;
    return known ? known : seen;
}
}
