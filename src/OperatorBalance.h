#pragma once

#include "TowerCombatTypes.h"

namespace td {

// Only raw simulations retain the original stats. All playable maps share one profile.
enum class OperatorProfile { Original, Battle };

struct OperatorStats {
    int maxHealth;
    int deployCost;
    int attack;
    int heal = 0;
    int skillHeal = 0;
};

constexpr OperatorStats StatsFor(TowerClass cls, OperatorProfile profile) {
    const auto i = static_cast<std::size_t>(cls);
    const int cost = kTowerSpecs[i].deployCost;
    if (profile == OperatorProfile::Battle) {
        switch (cls) {
        case TowerClass::Sniper:     return { 9, cost, 5};
        case TowerClass::Caster:     return { 9, cost, 4};
        case TowerClass::Guard:      return {14, cost, 5};
        case TowerClass::Defender:   return {16, cost, 4};
        case TowerClass::Vanguard:   return {12,    8, 4};
        case TowerClass::Medic:      return {10, cost, 0, 4, 3};
        case TowerClass::Supporter:  return {10, cost, 2};
        case TowerClass::Specialist: return {12, cost, 0}; // Only wall impacts deal damage.
        default: break;
        }
    }
    constexpr std::array<int, static_cast<std::size_t>(TowerClass::Count)> damage{
        2, 2, 3, 2, 2, 0, 1, 0};
    if (cls == TowerClass::Medic) return {10, cost, 0, 3, 2};
    return {10, cost, damage[i]};
}

} // namespace td
