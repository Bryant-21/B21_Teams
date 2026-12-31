#pragma once

#include <string>

namespace b21teams::companionteam {
struct TeamOptions {
    bool teamOrders{true}, powerArmorOrders{true}, companionInterjections{};
    bool unstickMembers{true}, unstickLead{}, staggerFollow{true};
    int unstickDistance{3000}, memberCarryBonus{};
    std::string followDistance{"medium"};
    std::string formation{"normal"};
    std::string affinityMode{"normal"};
    bool reviveMembers{true}, reviveLead{}, reviveUsesItems{}, reviveLowHealth{};
    int selfReviveSeconds{20};
    bool memberOutfits{}, autoSwitchOutfits{true}, hideHelmetOutOfCombat{};
    bool unlimitedAmmo{}, noPowerArmorDamage{}, noFallDamage{}, mortalMembers{}, syncWeaponDraw{}, catchUpOnDraw{};
    bool syncPowerArmor{}, killTracker{}, packMule{}, friendlyFire{}, sendHomeChoice{}, recruitSettlers{true}, betaTeamControl{};
};

TeamOptions Options();
}
