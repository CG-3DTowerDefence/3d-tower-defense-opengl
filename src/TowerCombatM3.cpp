// M3：禾田封顶蔓延 / 入田锚点与空间回弹 / 凛冬多源聚合 / 千骑践踏。
#include "Game.h"
#include "TowerRange.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

constexpr float kGoldenHealSeconds = 2.0F;
constexpr float kRecallBeyondCells = 2.0F;
constexpr int kStampedeMaxCells = static_cast<int>(td::kMaxVanguardStampedeCells);
constexpr int kStampedeHits = 4;
constexpr float kStampedeStagger = 0.35F;
constexpr int kStampedeDamage = 2;
constexpr float kBountyRefresh = 8.0F;

std::size_t ClassIndex(td::TowerClass cls) {
    return static_cast<std::size_t>(cls);
}

} // namespace

bool Game::HasActiveWinterSource() const {
    for (const Tower& tower : m_towers) {
        if (tower.m1Combat && tower.cls == td::TowerClass::Supporter && tower.combat.skillActive) {
            return true;
        }
    }
    return false;
}

td::TowerInstanceId Game::FindGoldenTileOwner(TileCoord cell) const {
    for (const GoldenTile& tile : m_goldenTiles) {
        if (tile.cell == cell) {
            return tile.ownerId;
        }
    }
    return td::kInvalidEntity;
}

bool Game::IsGoldenTileActive(TileCoord cell, td::TowerInstanceId ownerId) const {
    return FindGoldenTileOwner(cell) == ownerId && ownerId != td::kInvalidEntity;
}

void Game::SetEnemyBossTag(std::uint32_t id, bool boss) {
    const auto found = std::find_if(m_enemies.begin(), m_enemies.end(),
        [id](const Enemy& enemy) { return enemy.id == id; });
    if (found != m_enemies.end()) {
        found->isBossOrUnstoppable = boss;
    }
}

float Game::DistanceToGoldenFieldBoundary(const glm::vec3& position, td::TowerInstanceId ownerId) const {
    float best = std::numeric_limits<float>::infinity();
    for (const GoldenTile& tile : m_goldenTiles) {
        if (tile.ownerId != ownerId) {
            continue;
        }
        const glm::vec3 center = m_grid.CellCenter(tile.cell);
        const float dx = position.x - center.x;
        const float dz = position.z - center.z;
        best = std::min(best, std::sqrt(dx * dx + dz * dz));
    }
    return best;
}

std::optional<TileCoord> Game::ResolveValidRecallTile(TileCoord entryTile, td::TowerInstanceId ownerId) const {
    const auto legal = [this](TileCoord cell) {
        if (!m_grid.Contains(cell)) return false;
        if (!IsGroundWalkable(m_grid.At(cell).kind)) return false;
        if (FindTower(cell) != nullptr) return false;
        return CanRejoinRoute(cell, m_routes);
    };
    if (IsGoldenTileActive(entryTile, ownerId) && legal(entryTile)) {
        return entryTile;
    }
    TileCoord best = kInvalidCell;
    float bestDistance = std::numeric_limits<float>::infinity();
    const glm::vec3 from = m_grid.CellCenter(entryTile);
    for (const GoldenTile& tile : m_goldenTiles) {
        if (tile.ownerId != ownerId || !legal(tile.cell)) {
            continue;
        }
        const glm::vec3 delta = m_grid.CellCenter(tile.cell) - from;
        const float d2 = delta.x * delta.x + delta.z * delta.z;
        if (d2 < bestDistance) {
            bestDistance = d2;
            best = tile.cell;
        }
    }
    return best == kInvalidCell ? std::nullopt : std::optional<TileCoord>(best);
}

void Game::UpdateGoldenAnchors() {
    for (Enemy& enemy : m_enemies) {
        if (enemy.health <= 0 || enemy.inStasis || enemy.isFlying) continue;
        if (enemy.goldenAnchor.valid) {
            const bool portalMoved = enemy.teleportGeneration != enemy.anchorTeleportGen;
            const bool fieldGone = !IsGoldenTileActive(enemy.goldenAnchor.entryTile,
                                                       enemy.goldenAnchor.ownerId);
            if (portalMoved || fieldGone) {
                enemy.goldenAnchor.Clear();
            }
        }
        if (enemy.goldenAnchor.valid) {
            continue; // 已在田里：同领域移动不更新锚点
        }
        const auto cell = m_grid.WorldToCell(enemy.position);
        if (!cell) continue;
        const auto owner = FindGoldenTileOwner(*cell);
        if (owner == td::kInvalidEntity) continue;
        enemy.goldenAnchor.ownerId = owner;
        enemy.goldenAnchor.entryTile = *cell;
        enemy.goldenAnchor.valid = true;
        enemy.anchorTeleportGen = enemy.teleportGeneration;
    }
}

void Game::UpdateDefenderRecalls(float nowSec) {
    for (Enemy& enemy : m_enemies) {
        if (enemy.health <= 0 || enemy.inStasis || enemy.isFlying) continue;
        if (enemy.isBossOrUnstoppable || !enemy.goldenAnchor.valid) continue;
        const Tower* owner = nullptr;
        for (const Tower& tower : m_towers) {
            if (tower.m1Combat && tower.cls == td::TowerClass::Defender &&
                tower.combat.id == enemy.goldenAnchor.ownerId) {
                owner = &tower;
                break;
            }
        }
        if (owner == nullptr || !owner->combat.skillActive) continue;
        if (DistanceToGoldenFieldBoundary(enemy.position, enemy.goldenAnchor.ownerId) <=
            kRecallBeyondCells) {
            continue;
        }
        const auto activeTime = static_cast<float>(enemy.ActiveWaveTime(nowSec));
        if (!enemy.recallLimiter.CanRecall(activeTime)) continue;
        const auto dest = ResolveValidRecallTile(enemy.goldenAnchor.entryTile,
                                                 enemy.goldenAnchor.ownerId);
        if (!dest) continue; // 无合法落点：取消且不扣次数
        PushCombatVisualEvent({td::CombatVfxKind::DefenderRecall, owner->combat.id, enemy.id,
            enemy.position, m_grid.CellCenter(*dest), {0, 1, 0}, 0.0F, 0.45F});
        // 严格顺序：解绑 -> 重置坐标 -> 自增代际号 -> 恢复寻路 -> 记账
        enemy.blockedBy.reset();
        enemy.forced.reset();
        enemy.position = m_grid.CellCenter(*dest);
        ++enemy.teleportGeneration;
        enemy.anchorTeleportGen = enemy.teleportGeneration; // 回弹本身不算新入田
        enemy.movementTarget = NextEnemyStep(enemy, *dest, false);
        enemy.recallLimiter.RecordRecall(activeTime);
    }
}

void Game::TickStampedes(float deltaSeconds) {
    static_assert(StampedeHorse::kMaxPathCells == td::kMaxVanguardStampedeCells);
    for (StampedeHorse& horse : m_stampedes) {
        if (!horse.alive) continue;
        if (horse.delay > 0.0F) {
            horse.delay = std::max(0.0F, horse.delay - deltaSeconds);
            continue;
        }
        horse.delay = StampedeHorse::kCellTravelSeconds; // 每格推进节奏
        if (horse.step > 0) {
            for (Enemy& enemy : m_enemies) {
                if (enemy.health <= 0 || enemy.inStasis || enemy.isFlying) continue;
                const auto cell = m_grid.WorldToCell(enemy.position);
                if (!cell || *cell != horse.cell) continue;
                enemy.bountyOwnerId = horse.ownerId;
                enemy.bountyRemaining = kBountyRefresh;
                if (!enemy.id || enemy.id > m_capacity.maxEnemies)
                    throw std::logic_error("stampede enemy outside capacity");
                const auto bit = enemy.id - 1;
                const auto mask = std::uint64_t{1} << (bit % 64);
                const auto words = (m_capacity.maxEnemies + 63) / 64;
                auto& hits = m_steedHits.at(horse.group * words + bit / 64);
                if (!(hits & mask)) {
                    hits |= mask;
                    const auto impact = m_grid.CellCenter(horse.cell);
                    PushCombatVisualEvent({td::CombatVfxKind::SteedImpact, horse.ownerId, enemy.id,
                        impact, impact, {0, 1, 0}, 0.0F, 0.30F, 0, td::CombatVisualEvent::kSkill});
                    enemy.lastStampedeId = horse.sid;
                    ++enemy.stampedeHits;
                    ApplyDamage(enemy.id, DamageEvent{horse.ownerId, m_grid.CellCenter(horse.cell),
                                                      static_cast<float>(kStampedeDamage),
                                                      DamageType::Physical,
                                                      DamageCause::DirectAttack, true});
                }
            }
        }
        const int limit = horse.pathLen > 0 ? static_cast<int>(horse.pathLen) : kStampedeMaxCells;
        if (horse.step >= limit) {
            if (m_grid.Contains(horse.cell)) {
                const auto impact = m_grid.CellCenter(horse.cell);
                PushCombatVisualEvent({td::CombatVfxKind::SteedImpact, horse.ownerId, td::kInvalidEntity,
                    impact, impact, {0, 1, 0}, 0.0F, 0.30F, 0, td::CombatVisualEvent::kSkill});
            }
            auto& group = m_steedGroups.at(horse.group);
            if (group.sid != horse.sid || !group.remaining)
                throw std::logic_error("stampede group ownership mismatch");
            --group.remaining;
            horse.alive = false;
            continue;
        }
        if (horse.pathLen > 0) {
            const TileCoord next = horse.path[static_cast<std::size_t>(horse.step)];
            horse.prevCell = horse.cell;
            horse.axis = {next.x - horse.cell.x, next.z - horse.cell.z};
            horse.cell = next;
            ++horse.step;
        } else {
            const TileCoord next{horse.cell.x + horse.axis.x, horse.cell.z + horse.axis.z};
            if (m_grid.Contains(horse.cell) && !m_grid.Contains(next)) {
                const auto impact = m_grid.CellCenter(horse.cell);
                PushCombatVisualEvent({td::CombatVfxKind::SteedImpact, horse.ownerId, td::kInvalidEntity,
                    impact, impact, {0, 1, 0}, 0.0F, 0.30F, 0, td::CombatVisualEvent::kSkill});
            }
            horse.prevCell = horse.cell;
            horse.cell = next;
            ++horse.step;
        }
    }
    m_stampedes.erase(std::remove_if(m_stampedes.begin(), m_stampedes.end(),
        [](const StampedeHorse& horse) { return !horse.alive; }),
        m_stampedes.end());
}

void Game::ApplySupporterPulse(Tower& tower, bool second) {
    // 技能期双响冻结随全图凛冬全图生效（禁律冻结 0.6s，仍受 6s/1.2s FreezeLimiter 封顶）。
    const bool silence = td::EffectiveTowerMode(td::TowerClass::Supporter,
        tower.combat.activeSkillMode != td::TowerMode::Default
            ? tower.combat.activeSkillMode
            : tower.combat.mode) == td::TowerMode::Supporter_Silence;
    const glm::vec3 base = TowerBase(tower.placement.cell);
    PushCombatVisualEvent({td::CombatVfxKind::SupporterSkillWave, tower.combat.id, td::kInvalidEntity,
        base, base, {0, 1, 0}, 0.0F, second ? 0.72F : 0.64F,
        static_cast<std::uint8_t>(second ? 1 : 0),
        static_cast<std::uint8_t>(td::CombatVisualEvent::kSkill |
                                  (silence ? 0 : td::CombatVisualEvent::kVariant))});
    if (!silence) {
        return; // 浮律铃域只提供免代价层，不做冻结脉冲
    }
    for (Enemy& enemy : m_enemies) {
        if (enemy.health <= 0 || enemy.inStasis) continue;
        if (enemy.isBossOrUnstoppable) continue;
        const float granted = enemy.freezeLimiter.RequestFreezeDuration(
            static_cast<double>(enemy.ActiveTick(LogicTick())) * kLogicStepSeconds, 0.6F, enemy.IsFrozen());
        if (granted > 0.0F) {
            ApplyEnemyFreeze(enemy, granted);
        }
    }
}
