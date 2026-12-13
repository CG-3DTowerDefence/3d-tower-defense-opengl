#pragma once

#include "LevelMap.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace LevelEditorData {
inline const std::vector<EnemyTemplate>& Templates(const LevelConfig& config) {
    static const auto defaults = DefaultEnemyTemplates();
    return config.enemyTemplates.empty() ? defaults : config.enemyTemplates;
}

// F3 normalizes imported timelines before editing. A blank level may start at index zero.
inline bool HasTemplateReferences(const LevelConfig& config) {
    if (!config.spawnEvents.empty()) return true;
    for (const auto& wave : config.waves)
        if (!wave.groups.empty()) return true;
    return false;
}

inline bool CanMaterialize(const LevelConfig& config) {
    if (!config.enemyTemplates.empty()) return true;
    const auto n = static_cast<int>(Templates(config).size());
    for (const auto& wave : config.waves)
        for (const auto& g : wave.groups)
            if (g.enemyTemplateId < 0 || g.enemyTemplateId >= n) return false;
    for (const auto& e : config.spawnEvents)
        if (e.templateIndex < 0 || e.templateIndex >= n) return false;
    return true;
}

inline void Materialize(LevelConfig& config) {
    if (config.enemyTemplates.empty()) config.enemyTemplates = Templates(config);
}

inline void Append(LevelConfig& config, EnemyTemplate value, bool copyExisting) {
    if (config.enemyTemplates.empty() && (copyExisting || HasTemplateReferences(config)))
        Materialize(config);
    config.enemyTemplates.push_back(std::move(value));
}
inline int RockHp(const LevelConfig& cfg, TileCoord cell) {
    for (const auto& rock : cfg.breachableRocks)
        if (rock.cell == cell) return rock.maxHp;
    return 0;
}

inline bool RemoveRock(LevelConfig& cfg, TileCoord cell) {
    auto& rocks = cfg.breachableRocks;
    const auto it = std::find_if(rocks.begin(), rocks.end(), [cell](const auto& r) { return r.cell == cell; });
    if (it == rocks.end()) return false;
    rocks.erase(it);
    return true;
}

inline bool FixedObstacle(const LevelConfig& cfg, TileCoord cell) {
    return RockHp(cfg, cell) || std::find(cfg.pillarCells.begin(), cfg.pillarCells.end(), cell) != cfg.pillarCells.end();
}

inline bool Carrier(const LevelConfig& cfg, const WaveSpawnGroup& group) {
    const auto& list = Templates(cfg);
    return group.enemyTemplateId >= 0 && static_cast<std::size_t>(group.enemyTemplateId) < list.size() &&
           list[static_cast<std::size_t>(group.enemyTemplateId)].carrierCapacity > 0;
}

inline bool CanDeleteWave(const LevelConfig& cfg, int index) {
    return index != 0 || cfg.waves.size() < 2 ||
           cfg.waves[1].trigger.type != WaveTriggerType::ObstacleDestroyed;
}

inline std::string CellLabel(TileCoord c) {
    return "(" + std::to_string(c.x) + "," + std::to_string(c.z) + ")";
}

// Map tools may neither erase a watched object nor silently turn it into a dynamic box site.
inline std::string MapConflict(const LevelConfig& before, const LevelData& after) {
    const auto& cfg = after.config;
    for (std::size_t i = 0; i < cfg.waves.size(); ++i) {
        const auto& wave = cfg.waves[i];
        const auto cell = wave.trigger.obstacleCell;
        if (wave.trigger.type == WaveTriggerType::ObstacleDestroyed &&
            (!after.grid.Contains(cell) || (RockHp(before, cell) && !RockHp(cfg, cell)) ||
             (FixedObstacle(before, cell) && !FixedObstacle(cfg, cell)))) {
            return "第 " + std::to_string(i + 1) + " 波正在监听 " + CellLabel(cell) + "，请先修改触发器";
        }
        for (std::size_t j = 0; j < wave.groups.size(); ++j) {
            const auto& group = wave.groups[j];
            const auto unload = group.unloadCell;
            if (unload != kInvalidCell && (!after.grid.Contains(unload) ||
                (Carrier(cfg, group) && (!IsGroundWalkable(after.grid.At(unload).kind) || FixedObstacle(cfg, unload)))))
                return "第 " + std::to_string(i + 1) + " 波第 " + std::to_string(j + 1) +
                       " 组卸载格冲突 " + CellLabel(unload);
        }
    }
    try { cfg.ValidateObstacles(after.grid); }
    catch (const std::invalid_argument& error) { return error.what(); }
    return {};
}
} // namespace LevelEditorData
