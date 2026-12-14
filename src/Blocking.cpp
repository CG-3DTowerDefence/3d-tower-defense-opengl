#include "Game.h"

#include <algorithm>
#include <cmath>

const Game::Enemy* Game::FindEnemy(std::uint32_t id) const {
    const auto found = std::find_if(m_enemies.begin(), m_enemies.end(),
        [id](const Enemy& enemy) { return enemy.id == id && enemy.health > 0; });
    return found == m_enemies.end() ? nullptr : &*found;
}

int Game::BlockedCount(TileCoord tower) const {
    return static_cast<int>(std::count_if(m_enemies.begin(), m_enemies.end(),
        [tower](const Enemy& enemy) { return enemy.health > 0 && enemy.blockedBy == tower; }));
}

glm::vec3 Game::EnemyDisplayPosition(const Enemy& enemy) const {
    if (!enemy.blockedBy || !enemy.movementTarget) {
        return enemy.position;
    }
    const glm::vec3 travel = m_grid.CellCenter(*enemy.movementTarget) - enemy.position;
    const bool alongX = std::abs(travel.x) >= std::abs(travel.z);
    const glm::vec3 side = alongX ? glm::vec3{0.0F, 0.0F, 1.0F} : glm::vec3{1.0F, 0.0F, 0.0F};
    const glm::vec3 center = m_grid.CellCenter(*enemy.blockedBy);
    const float limit = m_grid.TileSize() * 0.47F;
    glm::vec3 display = enemy.position + side * enemy.blockOffset;
    display.x = std::clamp(display.x, center.x - limit, center.x + limit);
    display.z = std::clamp(display.z, center.z - limit, center.z + limit);
    return display;
}

void Game::ReleaseBlocks(TileCoord tower) {
    for (auto& enemy : m_enemies) {
        if (enemy.blockedBy == tower) {
            enemy.blockedBy.reset();
        }
    }
}

void Game::RefreshBlocks() {
    for (const auto& tower : m_towers) {
        if (!CanTowerAct(tower) || tower.onPad || IsTowerSubmerged(tower) || m_phase != Phase::Wave) {
            ReleaseBlocks(tower.placement.cell);
        }
    }
}

bool Game::TryAssignBlock(Enemy& enemy, const Tower& tower) {
    // Batch 3: unblockable units and cargo in Stasis can never be blocked.
    if (enemy.unblockable || enemy.inStasis) {
        return false;
    }
    if (enemy.health <= 0 || enemy.isFlying || enemy.IsAirdropping() ||
        enemy.spawnBurstElapsed < kEnemySpawnBurstSeconds ||
        enemy.forced || tower.onPad || IsTowerSubmerged(tower) || !CanTowerAct(tower)) {
        return false;
    }
    const auto cell = tower.placement.cell;
    if (enemy.blockedBy == cell) {
        return true;
    }
    // M1: capacity comes from the 8-class contract table for M1 towers, and from
    // the legacy preset stats for everything else.
    const int capacity = TowerBlockCapacity(tower);
    if (capacity == 0 || BlockedCount(cell) >= capacity) {
        return false;
    }
    const bool leftTaken = std::any_of(m_enemies.begin(), m_enemies.end(), [cell](const Enemy& other) {
        return other.health > 0 && other.blockedBy == cell && other.blockOffset < 0.0F;
    });
    enemy.blockedBy = cell;
    enemy.blockedById = tower.combat.id;
    enemy.blockOffset = capacity == 1 ? 0.0F : (leftTaken ? 0.24F : -0.24F);
    enemy.meleeProgress = 0.0;
    return true;
}

bool Game::AdvanceBlocking(Enemy& enemy, TileCoord cell, float seconds) {
    if (enemy.isFlying || enemy.IsAirdropping()) {
        enemy.blockedBy.reset();
        return false;
    }
    const auto tower = std::find_if(m_towers.begin(), m_towers.end(),
        [cell](const Tower& candidate) { return candidate.placement.cell == cell; });
    if (tower == m_towers.end() || !TryAssignBlock(enemy, *tower)) {
        enemy.blockedBy.reset();
        return false;
    }
    // Settle just inside the block tile so terrain and attack-range queries agree at the boundary.
    if (m_grid.WorldToCell(enemy.position) != cell) {
        const glm::vec3 delta = m_grid.CellCenter(cell) - enemy.position;
        enemy.position += delta * 0.001F;
    }
    AdvanceEnemyFloor(enemy, m_grid.At(cell).effect, seconds);
    if (enemy.health <= 0) {
        enemy.blockedBy.reset();
        return true;
    }
    if (!enemy.AttackReady(m_waveClock)) return true;
    // E8: overloaded enemies swing faster. E4: the opening strike is a one-time nuke.
    const float swingSeconds = seconds * (enemy.IsOverloaded() ? enemy.overloadAttackSpeedMult : 1.0F);
    enemy.meleeProgress += static_cast<double>(swingSeconds);
    const double hits = std::floor(enemy.meleeProgress / kEnemyMeleeInterval);
    enemy.meleeProgress -= hits * kEnemyMeleeInterval;
    if (hits > 0.0) {
        tower->hitFlashRemaining = kHitFlashSeconds;
    }
    int damagePerHit = EnemyAttack(enemy);
    if (hits > 0.0 && enemy.openingStrikeAvailable) {
        damagePerHit = std::max(1, static_cast<int>(std::lround(
            static_cast<float>(damagePerHit) * enemy.openingStrikeMultiplier)));
        enemy.openingStrikeAvailable = false; // once per lifetime, never refreshed
        PushCombatVisualEvent({td::CombatVfxKind::EnemyOpeningStrike, static_cast<td::EntityId>(enemy.id),
                               tower->combat.id, EnemyDisplayPosition(enemy), TowerBase(cell),
                               {0.0F, 1.0F, 0.0F}, 0.0F, 0.42F, 0, td::CombatVisualEvent::kCritical});
    }
    tower->health -= static_cast<int>(std::min(static_cast<double>(tower->health),
                                              hits * damagePerHit));
    if (tower->health == 0) {
        RemoveTowerAt(cell);
        SetTerrainNotice("Tower defeated in melee");
    }
    // Batch 3: E7 hammers splatter the cross-shaped neighbourhood, gated by pure
    // world-space height difference instead of tile kind.
    if (enemy.meleeSplashOrthogonal && hits > 0.0 && enemy.health > 0) {
        MeleeSplashTowers(enemy, cell, damagePerHit);
    }
    return true;
}
