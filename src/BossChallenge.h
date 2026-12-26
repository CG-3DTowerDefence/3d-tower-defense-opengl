#pragma once

#include "LevelMap.h"
#include <cstdlib>

inline constexpr char kBossChallengeId[] = "custom_stage_5";

struct BossState {
    struct Stage {
        float speed;
        int attack;
    };
    inline static constexpr Stage stages[] = {{0.46F, 2}, {0.56F, 2}, {0.70F, 3}};
    int phase = 0;
    TileCoord target = kInvalidCell;
    float warning = 0.0F;
    float cooldown = 4.0F;
    static constexpr float kCastSeconds = 2.5F;

    bool Threatens(TileCoord cell) const {
        if (target == kInvalidCell) return false;
        if (phase == 1) return cell == target;
        if (phase == 2) return cell.x == target.x || cell.z == target.z;
        // Final phase adds diagonal neighbours to the two burning lanes.
        return cell.x == target.x || cell.z == target.z ||
               (std::abs(cell.x - target.x) == 1 && std::abs(cell.z - target.z) == 1);
    }
};

EnemyTemplate MakeChallengeBoss();
void AddBossToFinalStage(LevelData& level);
