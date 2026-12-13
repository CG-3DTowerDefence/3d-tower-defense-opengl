#pragma once

#include "LevelEditor.h"
#include "LevelEditorData.h"

#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace editor_test {
inline unsigned checks = 0;

inline void Check(bool ok, const char* expression, const char* file, int line) {
    ++checks;
    if (!ok) {
        std::fprintf(stderr, "%s:%d check %u failed: %s\n", file, line, checks, expression);
        std::exit(EXIT_FAILURE);
    }
}

#define CHECK(...) editor_test::Check(static_cast<bool>((__VA_ARGS__)), #__VA_ARGS__, __FILE__, __LINE__)

inline int Finish() {
    std::printf("%u checks passed\n", checks);
    return checks ? EXIT_SUCCESS : EXIT_FAILURE;
}

template<class F> bool Rejected(F action) {
    try { action(); }
    catch (const std::invalid_argument&) { return true; }
    return false;
}

using T = EnemyTemplateId;
inline LevelData Fixture(T id = T::B1) {
    LevelData level{LevelConfig{}, MapGrid{12, 6, 1.0F}};
    auto& cfg = level.config;
    cfg.id = LevelId::Custom;
    cfg.customId = cfg.name = cfg.displayName = "editor";
    cfg.groundSpawns = {{0, 2}};
    cfg.goals = {{11, 2}};
    cfg.enemyTemplates = {MakeEnemyTemplate(id)};
    cfg.waves.emplace_back().groups.emplace_back();
    for (int z = 0; z < 6; ++z)
        for (int x = 0; x < 12; ++x)
            level.grid.SetTile({x,z}, {TileKind::Path, 0, true});
    level.grid.SetTile({0,2}, {TileKind::Start, 0});
    level.grid.SetTile({11,2}, {TileKind::Goal, 0});
    return level;
}

inline LevelData RoundTrip(const LevelData& level) {
    return ParseLevelJson(SerializeLevelJson(level), LevelId::Custom, false);
}

inline void Click(LevelEditor& editor, TileCoord cell, bool shift = false) {
    editor.UpdatePointer(true, cell, shift);
    editor.UpdatePointer(false, cell);
    editor.RefreshPreview();
}
} // namespace editor_test
