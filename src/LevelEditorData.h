#pragma once

#include "LevelMap.h"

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
} // namespace LevelEditorData
