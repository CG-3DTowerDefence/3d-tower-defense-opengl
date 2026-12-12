#pragma once

#include <cstddef>
#include <stdexcept>
#include <utility>
#include <vector>

struct CombatCapacityPlan {
    static constexpr std::size_t enemyLimit = 16384;
    static constexpr std::size_t byteLimit = 128 * 1024 * 1024;
    static constexpr std::size_t gridLimit = 32 * 24;
    std::size_t gridCells = 0, deployableCells = 0;
    std::size_t scheduledEnemies = 0, maxEnemies = 0, carrierSlots = 0;
    std::size_t maxSplits = 0, maxLegacyBursts = 0;
    std::size_t maxProjectiles = 0, maxStampedes = 0, budgetBytes = 0;
};

template<class T>
void CheckedPush(std::vector<T>& pool, typename std::vector<T>::value_type item) {
    if (pool.size() >= pool.capacity()) throw std::logic_error("combat pool capacity violated");
    pool.push_back(std::move(item));
}
