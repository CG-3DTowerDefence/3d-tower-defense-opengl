#pragma once

#include "LevelMap.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace LevelEditorData {
inline constexpr TileCoord kNoCell{-1, -1};
inline constexpr TileKind kTerrainKinds[]{
    TileKind::Path, TileKind::NoDeployGround, TileKind::Build, TileKind::NoDeployHighGround,
    TileKind::Fence, TileKind::Pit, TileKind::Void};
inline constexpr const char* kTerrainLabels[]{
    "可部署地面", "不可部署地面", "可部署高台", "不可部署高台", "围栏 (敌不可达)", "深坑", "虚空"};

inline float TerrainBrushHeight(TileKind kind, float height) {
    if (kind == TileKind::Build || kind == TileKind::NoDeployHighGround) {
        return height > 0.0F ? height : kDefaultHighGroundHeight;
    }
    if (kind == TileKind::Pit) return height < 0.0F ? height : MapGrid::kPitDepth;
    return std::max(0.0F, height);
}

inline bool HasMarker(const std::vector<TileCoord>& markers, TileCoord cell) {
    return std::find(markers.begin(), markers.end(), cell) != markers.end();
}

inline void RemoveMarker(std::vector<TileCoord>& markers, TileCoord cell) {
    markers.erase(std::remove(markers.begin(), markers.end(), cell), markers.end());
}
inline constexpr glm::vec3 kFungiColors[]{
    {0.24F, 0.92F, 1.0F}, {1.0F, 0.22F, 0.72F}, {0.64F, 0.36F, 1.0F},
    {1.0F, 0.78F, 0.22F}, {0.24F, 1.0F, 0.56F}, {1.0F, 0.42F, 0.36F},
    {0.29F, 0.66F, 1.0F}};
inline constexpr const char* kFacingAxisLabels[]{"-Z (北)", "+X (东)", "+Z (南)", "-X (西)"};

inline constexpr int kRockBrush = 6;
inline constexpr int kFirstScenePropBrush = 7;
template <std::size_t N>
void SetText(std::array<char, N>& target, std::string_view value) {
    const auto length = std::min(N - 1, value.size());
    std::copy_n(value.begin(), length, target.begin());
    target[length] = '\0';
}

inline Facing RotateFacingCw(Facing f) {
    return static_cast<Facing>((static_cast<int>(f) + 1) % 4);
}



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
inline void MoveWaypoint(WaveSpawnGroup& group, std::size_t from, std::size_t to) {
    std::swap(group.waypoints.at(from), group.waypoints.at(to));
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
