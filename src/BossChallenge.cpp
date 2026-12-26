#include "BossChallenge.h"
#include "Game.h"

#include <algorithm>
#include <utility>

EnemyTemplate MakeChallengeBoss() {
    EnemyTemplate boss;
    boss.name = "塔露拉";
    boss.tier = EnemyTier::Boss;
    boss.iconKind = EnemyIconKind::Elite;
    boss.scale = 1.60F;
    boss.maxHp = 84;
    boss.moveSpeed = BossState::stages[0].speed;
    boss.attackDamage = BossState::stages[0].attack;
    boss.baseWeight = 5;
    boss.pitImmune = true;
    boss.goalDamage = 30;
    return boss;
}

void AddBossToFinalStage(LevelData& level) {
    auto& cfg = level.config;
    if (cfg.id != LevelId::Builtin || cfg.customId != kBossChallengeId || cfg.waves.empty()) return;
    if (!cfg.enemyTemplates.empty() && cfg.enemyTemplates.back().tier == EnemyTier::Boss) return;
    // The fifth stage uses implicit defaults. Preserve their original indices
    // while extending the final wave and its capacity plan exactly once.
    cfg.NormalizeTimeline();
    if (cfg.enemyTemplates.empty()) cfg.enemyTemplates = DefaultEnemyTemplates();
    WaveSpawnGroup group;
    group.offsetSeconds = 0.5F;
    group.enemyTemplateId = static_cast<int>(cfg.enemyTemplates.size());
    group.isKeyTarget = true;
    // JT8-3 lists its portals in traversal order. Ground waypoints wait at
    // the entrance before teleporting, without stopping combat or phase changes.
    constexpr float portalWaitSeconds = 3.0F;
    group.pathMode = SpawnPathMode::Waypoints;
    group.waypoints.reserve(cfg.portals.size());
    for (const auto& portal : cfg.portals)
        group.waypoints.push_back({portal.entryCell, portalWaitSeconds});
    cfg.enemyTemplates.push_back(MakeChallengeBoss());
    cfg.waves.back().groups.push_back(std::move(group));
}

void Game::UpdateBoss(float deltaSeconds) {
    const auto found = std::find_if(m_enemies.begin(), m_enemies.end(),
        [this](const Enemy& e) { return IsBoss(e) && e.health > 0; });
    if (found == m_enemies.end() || m_baseHealth == 0) {
        m_boss = {};
        return;
    }

    Enemy& boss = *found;
    auto& cast = m_boss;
    const int next = (boss.health * 3 <= boss.MaxHealth() || boss.ageSeconds >= 24.0F) ? 3 :
                     (boss.health * 3 <= 2 * boss.MaxHealth() || boss.ageSeconds >= 12.0F) ? 2 : 1;
    if (next > cast.phase) {
        // A new pattern always gets a full telegraph, even across both HP gates.
        cast = {};
        cast.phase = next;
        if (next > 1) {
            cast.cooldown = 0.6F;
            boss.customSpeed = BossState::stages[next - 1].speed;
            boss.customAttack = BossState::stages[next - 1].attack;
            PushCombatVisualEvent({td::CombatVfxKind::EnemyOverloadBurst, boss.id,
                td::kInvalidEntity, boss.position, boss.position, {0,1,0}, 0.0F, 0.8F});
        }
    }
    if (!boss.AbilityReady(m_waveClock)) return;
    if (cast.target == kInvalidCell) {
        cast.cooldown = std::max(0.0F, cast.cooldown - deltaSeconds);
        if (cast.cooldown > 0.0F || m_towers.empty()) return;
        const auto last = std::max_element(m_towers.begin(), m_towers.end(),
            [](const Tower& a, const Tower& b) { return a.deployOrder < b.deployOrder; });
        cast.target = last->placement.cell;
        cast.warning = BossState::kCastSeconds;
        return;
    }
    cast.warning = std::max(0.0F, cast.warning - deltaSeconds);
    if (cast.warning > 0.0F) return;

    // Lock the tile, not the tower. A retreat can dodge the mark, but its
    // replacement would still be hit. Iterate backwards to allow removal.
    const auto impact = [this, &boss](TileCoord cell) {
        const glm::vec3 p = m_grid.CellCenter(cell);
        PushCombatVisualEvent({td::CombatVfxKind::EnemyExplodeBurst, boss.id, td::kInvalidEntity,
            p, p, {0.65F, 1.0F, 0.0F}, 0.0F, 0.65F, 0, td::CombatVisualEvent::kVariant});
    };
    impact(cast.target);
    for (std::size_t i = m_towers.size(); i > 0; --i) {
        auto& tower = m_towers[i-1];
        const auto cell = tower.placement.cell;
        if (!cast.Threatens(cell)) continue;
        if (cell != cast.target) impact(cell);
        tower.hitFlashRemaining = kHitFlashSeconds;
        tower.health = std::max(0, tower.health - (cast.phase == 1 ? 2 : 3));
        if (cast.phase == 3) {
            tower.burnDps = 1.0F;
            tower.burnRemaining = 2.1F;
        }
        if (tower.health == 0) RemoveTowerAt(cell);
    }
    cast.target = kInvalidCell;
    cast.cooldown = cast.phase == 3 ? 3.5F : 5.5F;
}
