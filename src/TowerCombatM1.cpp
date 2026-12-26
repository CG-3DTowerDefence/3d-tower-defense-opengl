// M1 8 职业最小实战闭环：把 td::TowerCombatState 接进 Game::Tower。
//
// 分层原则（与既有 5 预设路径完全并行，零回归）：
//   * m1Combat == false 的塔仍由 FireTowers / StatsOf 驱动，行为一字不改；
//   * m1Combat == true 的塔只有一个真相源：td::StepTower（冷却 / 攻速 / 触发帧 /
//     技能计时 / 技力），本文件只负责"触发帧到了之后结算什么效果"。
#include "Game.h"
#include "TowerRange.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace {

constexpr int kBountyReward = 2;
constexpr float kBountySeconds = 8.0F;

std::size_t ClassIndex(td::TowerClass cls) {
    return static_cast<std::size_t>(cls);
}

// 地图地块 -> td 部署契约地块（M1 部署判定的唯一映射）
td::TileKind ToTdTile(const Tile& tile) {
    switch (tile.kind) {
        case TileKind::Fence:
            return td::TileKind::Fence;
        case TileKind::Pit:
        case TileKind::Void:
            return td::TileKind::Void;
        case TileKind::Build:
            return tile.height > 0.0F ? td::TileKind::HighGround : td::TileKind::Ground;
        case TileKind::Path:
            return td::TileKind::Ground;
        case TileKind::Start:
        case TileKind::Goal:
        case TileKind::NoDeployGround:
        case TileKind::Ground:
        case TileKind::Obstacle:
        case TileKind::NoDeployHighGround:
            return td::TileKind::Wall;
    }
    return td::TileKind::Wall;
}

} // namespace

int Game::TowerBlockCapacity(const Tower& tower) const {
    if (!tower.m1Combat) {
        return StatsOf(tower.placement.preset).blockCount;
    }
    // M1：围栏/高台恒 0，近卫地面 0 -> 技能期 2，重装 3，先锋/特种 2。
    return td::GetEffectiveBlock(tower.cls, tower.combat.deployedTile, tower.combat.skillActive);
}

Game::Placement Game::CheckPlacementM1(TileCoord cell, td::TowerClass cls) const {
    if (m_phase == Phase::Victory || m_phase == Phase::Defeat) {
        return Placement::GameOver;
    }
    if (!m_grid.Contains(cell)) {
        return Placement::OutsideMap;
    }
    const auto structures = StructuresAt(cell);
    if (structures.blocksTower) {
        return Placement::Occupied;
    }
    if (IsPortalCell(cell)) {
        return Placement::Blocked;
    }
    if (!structures.pad && !td::CanDeployOn(cls, ToTdTile(m_grid.At(cell)))) {
        return Placement::WrongHeight;
    }
    if (m_redeployM1[ClassIndex(cls)] > 0.0F) {
        return Placement::Redeploying;
    }
    if (m_cost < OperatorStatsFor(cls).deployCost) {
        return Placement::InsufficientCost;
    }
    if (!structures.pad && m_environment.IsDark(cell)) {
        return Placement::Dark;
    }
    return Placement::Allowed;
}

Game::Placement Game::PlaceTowerM1(TileCoord cell, td::TowerClass cls, Facing facing) {
    const Placement check = CheckPlacementM1(cell, cls);
    if (check != Placement::Allowed) {
        return check;
    }
    const auto stats = OperatorStatsFor(cls);
    const int cost = stats.deployCost;
    const bool onPad = HasPad(cell);
    const td::TileKind tdTile = onPad ? td::TileKind::HighGround : ToTdTile(m_grid.At(cell));
    const TowerPlacement placement{cell, TowerPreset::Line, facing};
    const auto instance = NewTowerId(cell);
    CheckedPush(m_towers, {placement});
    Tower& tower = m_towers.back();
    tower.onPad = onPad;
    tower.deployOrder = ++m_nextDeployOrder;
    tower.m1Combat = true;
    tower.cls = cls;
    tower.paidCost = cost;
    tower.health = tower.maxHealth = stats.maxHealth;
    tower.combat.id = instance;
    tower.combat.cls = cls;
    tower.combat.deployedTile = tdTile;
    tower.combat.state = td::TowerState::Idle;
    tower.combat.sp = 0.0F;
    tower.combat.maxSp = 100.0F;

    m_cost -= cost;
    m_environment.AddTowerLight(placement);
    // M2/M3: 重装部署脚下立刻生田（只种自己那一格，之后按 3×3 逐格蔓延）
    if (cls == td::TowerClass::Defender) {
        m_towers.back().goldenSpreadTimer = 0.0F;
        EnsureGoldenTile(cell, instance);
    }
    if (m_phase == Phase::Wave) {
        for (auto& enemy : m_enemies) {
            if (m_grid.WorldToCell(enemy.position) == placement.cell) {
                TryAssignBlock(enemy, tower);
            }
        }
    }
    return Placement::Allowed;
}

bool Game::ActivateTowerSkillM1(TileCoord cell) {
    const auto tower = std::find_if(m_towers.begin(), m_towers.end(),
        [cell](const Tower& candidate) { return candidate.placement.cell == cell; });
    if (tower == m_towers.end() || !tower->m1Combat) {
        return false;
    }
    if (!td::TryActivateSkill(tower->combat)) {
        return false;
    }
    return true;
}

bool Game::SetTowerSp(TileCoord cell, float sp) {
    const auto tower = std::find_if(m_towers.begin(), m_towers.end(),
        [cell](const Tower& candidate) { return candidate.placement.cell == cell; });
    if (tower == m_towers.end()) {
        return false;
    }
    tower->combat.sp = std::clamp(sp, 0.0F, tower->combat.maxSp);
    return true;
}

bool Game::SetTowerHealth(TileCoord cell, int health) {
    const auto tower = std::find_if(m_towers.begin(), m_towers.end(),
        [cell](const Tower& candidate) { return candidate.placement.cell == cell; });
    if (tower == m_towers.end()) {
        return false;
    }
    tower->health = std::clamp(health, 0, tower->maxHealth);
    return true;
}

bool Game::SetTowerBurn(TileCoord cell, float dps, float seconds) {
    const auto tower = std::find_if(m_towers.begin(), m_towers.end(),
        [cell](const Tower& candidate) { return candidate.placement.cell == cell; });
    if (tower == m_towers.end()) {
        return false;
    }
    tower->burnDps = std::max(0.0F, dps);
    tower->burnRemaining = std::max(0.0F, seconds);
    tower->burnDamageAccum = 0.0F;
    return true;
}

const Game::Pillar* Game::PrecisionPillar(const Tower& tower) const {
    const TileCoord origin = tower.placement.cell;
    const Facing facing = tower.placement.facing;
    const glm::vec3 base = TowerBase(origin);
    const td::TowerRangeSpec spec =
        td::GetTowerRangeSpec(td::TowerClass::Sniper, td::TowerMode::Sniper_Precision, false);
    const Pillar* target = nullptr;
    float best = std::numeric_limits<float>::infinity();
    for (const auto& pillar : m_pillars) {
        if (pillar.collapsed || pillar.fallStep) continue;
        if (!td::IsCellInTowerRange(td::TowerClass::Sniper, td::TowerMode::Sniper_Precision,
                                    origin, facing, false, m_grid, pillar.cell)) {
            continue;
        }
        const glm::vec3 delta = m_grid.CellCenter(pillar.cell) - base;
        if (std::abs(delta.y) > spec.maxDeltaY) continue;
        const float d2 = delta.x * delta.x + delta.z * delta.z;
        if (d2 < best) {
            target = &pillar;
            best = d2;
        }
    }
    return target;
}

bool Game::HasValidTargetM1(const Tower& tower) const {
    const TileCoord origin = tower.placement.cell;
    const Facing facing = tower.placement.facing;
    const glm::vec3 base = TowerBase(origin);
    const auto enemyInRange = [&](const Enemy& e, td::TowerMode mode, bool skillRange) {
        return e.CanAcquireEnemy() &&
               td::IsTargetInTowerRange(tower.cls, mode, origin, facing, skillRange, m_grid,
                                        base, e.position, kEnemyHalfWidth, e.isFlying);
    };

    switch (tower.cls) {
        case td::TowerClass::Sniper: {
            const bool overload = tower.combat.skillActive;
            const auto mode = td::EffectiveTowerMode(tower.cls,
                overload ? tower.combat.activeSkillMode : tower.combat.mode);
            for (const Enemy& e : m_enemies) {
                if (enemyInRange(e, mode, overload)) return true;
            }
            return mode == td::TowerMode::Sniper_Precision && PrecisionPillar(tower) != nullptr;
        }
        case td::TowerClass::Caster: {
            const auto mode = td::EffectiveTowerMode(tower.cls, tower.combat.mode);
            for (const Enemy& e : m_enemies) {
                if (enemyInRange(e, mode, false)) return true;
            }
            return false;
        }
        case td::TowerClass::Guard:
            // 近卫常态纯蛰伏：未开大时永远没有攻击目标。
            if (!tower.combat.skillActive) return false;
            for (const Enemy& e : m_enemies) {
                if (enemyInRange(e, td::TowerMode::Default, true)) return true;
            }
            return false;
        case td::TowerClass::Defender:
            if (BlockedCount(origin) > 0) return true;
            for (const Enemy& e : m_enemies) {
                if (enemyInRange(e, td::TowerMode::Default, false)) return true;
            }
            return false;
        case td::TowerClass::Vanguard:
            for (const Enemy& e : m_enemies) {
                if (enemyInRange(e, td::TowerMode::Default, false)) return true;
            }
            return false;
        case td::TowerClass::Medic: {
            for (const Tower& other : m_towers) {
                if (!td::IsTargetInTowerRange(td::TowerClass::Medic, td::TowerMode::Default,
                                              origin, facing, false, m_grid, base,
                                              TowerBase(other.placement.cell), 0.0F, false)) {
                    continue;
                }
                if (other.health < other.maxHealth) return true;
                // M3：满血但带可驱散负面 -> 纯净化也算合法目标
                if (other.effects.frozenRemaining > 0.0F || other.burnRemaining > 0.0F) return true;
            }
            return false;
        }
        case td::TowerClass::Supporter: {
            const auto mode = td::EffectiveTowerMode(tower.cls, tower.combat.mode);
            for (const Enemy& e : m_enemies) {
                if (enemyInRange(e, mode, false)) return true;
            }
            return false;
        }
        case td::TowerClass::Specialist: {
            const auto mode = td::EffectiveTowerMode(tower.cls, tower.combat.mode);
            for (const Enemy& e : m_enemies) {
                if (enemyInRange(e, mode, false)) return true;
            }
            return false;
        }
        case td::TowerClass::Count:
            break;
    }
    return false;
}

void Game::UpdateTowersM1(float deltaSeconds) {
    // 悬赏印记自然衰减
    for (Enemy& enemy : m_enemies) {
        if (enemy.SkipTimers(LogicTick()) || enemy.bountyRemaining <= 0.0F) continue;
        enemy.bountyRemaining = std::max(0.0F, enemy.bountyRemaining - deltaSeconds);
        if (enemy.bountyRemaining <= 0.0F) {
            enemy.bountyOwnerId = 0;
        }
    }
    if (m_towers.empty()) {
        UpdateGoldenTiles(deltaSeconds);
        TickStampedes(deltaSeconds);
        return;
    }
    // M2: 禾田蔓延 / 残留 / HoT
    TickGoldenSpread(deltaSeconds);
    UpdateGoldenTiles(deltaSeconds);
    HealTowerFromGoldenTiles(deltaSeconds);
    // M3: 入田锚点 + 重装空间回弹 + 千骑践踏 + 翡翠晶幕衰减
    UpdateGoldenAnchors();
    UpdateDefenderRecalls(static_cast<float>(m_waveClock));
    TickStampedes(deltaSeconds);
    for (Tower& tower : m_towers) {
        if (tower.m1Combat) {
            tower.combat.emeraldVeilSec = std::max(0.0F, tower.combat.emeraldVeilSec - deltaSeconds);
        }
    }

    // M3 凛冬多源聚合：冻结环境 + 任意存活辅助大招；视觉权重在 Advance 内平滑。
    const bool winterActive = m_environment.State() == EnvironmentState::Freeze ||
                              HasActiveWinterSource();

    for (Tower& tower : m_towers) {
        if (!tower.m1Combat) {
            continue;
        }
        if (tower.bountyCooldown > 0.0F) {
            tower.bountyCooldown = std::max(0.0F, tower.bountyCooldown - deltaSeconds);
        }
        // M2: 术士集火叠层 2.5s 逐层衰减
        if (tower.cls == td::TowerClass::Caster && tower.focusStacks > 0) {
            tower.focusDecayRemaining = std::max(0.0F, tower.focusDecayRemaining - deltaSeconds);
            if (tower.focusDecayRemaining <= 0.0F) {
                tower.focusStacks = 0;
            }
        }
        const bool hadSkill = tower.combat.skillActive;
        const bool hasTarget = HasValidTargetM1(tower);
        const td::StepEvents events = td::StepTower(tower.combat, deltaSeconds, hasTarget, winterActive);
        if (events.attackTriggered) {
            ResolveTowerAttackM1(tower);
        }
        if (events.skillTriggered) {
            ResolveTowerSkillM1(tower);
        }
        if (events.skillSecondTriggered) {
            // 术士 / 辅助的次级事件帧：双响脉冲
            if (tower.cls == td::TowerClass::Supporter) {
                ApplySupporterPulse(tower, true);
            } else {
                ResolveTowerSkillM1(tower);
            }
        }
        if (tower.cls == td::TowerClass::Supporter && events.skillTriggered) {
            ApplySupporterPulse(tower, false);
        }
        if (hadSkill && !tower.combat.skillActive) {
            // 近卫收刀立刻解绑阻挡（阻挡上限从 2 掉回 0）。
            ReleaseBlocks(tower.placement.cell);
            RefreshBlocks();
        }
    }
}

void Game::ResolveTowerAttackM1(Tower& tower, bool specialistSkill) {
    const int damage = OperatorStatsFor(tower.cls).attack;
    const TileCoord origin = tower.placement.cell;
    const Facing facing = tower.placement.facing;
    const glm::vec3 base = TowerBase(origin);
    const TowerPlacement& placement = tower.placement;
    const auto owner = tower.combat.id;

    const auto inRange = [&](const Enemy& enemy, td::TowerMode mode, bool skillRange) {
        return td::IsTargetInTowerRange(tower.cls, mode, origin, facing, skillRange, m_grid,
                                        base, enemy.position, kEnemyHalfWidth, enemy.isFlying);
    };
    const auto nearest = [&](td::TowerMode mode, bool skillRange, bool preferAir) -> Enemy* {
        Enemy* best = nullptr;
        float bestScore = std::numeric_limits<float>::infinity();
        for (Enemy& enemy : m_enemies) {
            if (!enemy.CanAcquireEnemy()) continue;
            if (!inRange(enemy, mode, skillRange)) continue;
            const glm::vec3 delta = enemy.position - base;
            const float d2 = delta.x * delta.x + delta.z * delta.z;
            const float score = (preferAir && enemy.isFlying) ? d2 - 1.0e4F : d2;
            if (score < bestScore) {
                bestScore = score;
                best = &enemy;
            }
        }
        return best;
    };
    const auto damageEnemy = [&](Enemy& enemy, int amount, DamageType type) {
        ApplyDamage(enemy.id, DamageEvent{owner, base, static_cast<float>(amount), type,
                                         DamageCause::DirectAttack, true});
    };
    const auto fire = [&](Enemy& target, int amount, DamageType type) {
        Launch(tower, {BarrelTip(placement, m_grid), target.id, placement, amount,
                                 std::nullopt, base, type});
    };
    const auto cleave = [&](td::TowerMode mode, bool skillRange, int maxTargets, int amount, DamageType type) {
        int hits = 0;
        for (Enemy& enemy : m_enemies) {
            if (hits >= maxTargets) break;
            if (!enemy.CanAffectEnemy()) continue;
            if (!inRange(enemy, mode, skillRange)) continue;
            damageEnemy(enemy, amount, type);
            ++hits;
        }
    };
    // 特种固定部署轴向推离（Void / 深坑走既有 forced-motion 坠落杀）
    const auto pushAlongFacing = [&](int cells, bool slamAllowed, bool skillRange) {
        const TileCoord axis = ForwardStep(placement.facing);
        const glm::vec3 unit{static_cast<float>(axis.x), 0.0F, static_cast<float>(axis.z)};
        for (Enemy& enemy : m_enemies) {
            if (!enemy.CanAffectEnemy()) continue;
            if (!inRange(enemy, td::TowerMode::Specialist_Push, skillRange)) continue;
            const auto cell = m_grid.WorldToCell(enemy.position);
            if (!cell) continue;
            TileCoord dest = *cell;
            int travelCells = 0;
            bool blockedByWall = false;
            for (int step = 0; step < cells; ++step) {
                const TileCoord candidate{dest.x + axis.x, dest.z + axis.z};
                if (!m_grid.Contains(candidate)) {
                    break; // 地图外围无形边界：只阻止位移，无撞伤无眩晕
                }
                const TileKind kind = m_grid.At(candidate).kind;
                const bool pit = kind == TileKind::Pit || kind == TileKind::Void;
                if (pit) {
                    if (HasPad(candidate)) break;
                    dest = candidate;
                    ++travelCells;
                    break;
                }
                if (FindTower(candidate) != nullptr || !WalkableForRecovery(candidate, std::nullopt)) {
                    blockedByWall = kind == TileKind::Obstacle || kind == TileKind::NoDeployHighGround ||
                                    kind == TileKind::Fence || FindPillar(candidate) != nullptr ||
                                    HasBreachableRock(candidate) || HasBox(candidate);
                    break;
                }
                dest = candidate;
                ++travelCells;
            }
            // 额外探一步：推满 `cells` 格后再撞到的墙也算撞墙（紧贴墙面时 travelCells = 0 不计）。
            if (travelCells == cells) {
                const TileCoord probe{dest.x + axis.x, dest.z + axis.z};
                if (m_grid.Contains(probe)) {
                    const TileKind probeKind = m_grid.At(probe).kind;
                    const bool probePit = probeKind == TileKind::Pit || probeKind == TileKind::Void;
                    if (!probePit &&
                        (FindTower(probe) != nullptr || !WalkableForRecovery(probe, std::nullopt))) {
                        blockedByWall = probeKind == TileKind::Obstacle ||
                                        probeKind == TileKind::NoDeployHighGround ||
                                        probeKind == TileKind::Fence ||
                                        FindPillar(probe) != nullptr ||
                                        HasBreachableRock(probe) || HasBox(probe);
                    }
                }
            }
            const bool intoPit = m_grid.At(dest).kind == TileKind::Pit ||
                                 m_grid.At(dest).kind == TileKind::Void;
            if (intoPit && enemy.pitImmune) continue;
            if (dest != *cell) {
                enemy.blockedBy.reset();
                enemy.blockedFeedback = 0.0F;
                const float size = m_grid.TileSize();
                const float distance = static_cast<float>(travelCells) * size;
                const float offset = glm::dot(enemy.position - m_grid.CellCenter(*cell), unit);
                const float entry = (distance - 0.5F * size - offset) / distance;
                enemy.forced = ForcedMotion{*cell, dest, enemy.position,
                    enemy.position + unit * distance, std::clamp(entry, 0.0F, 1.0F) * kDisplacementSeconds,
                    0.0F, intoPit, owner};
                if (intoPit) {
                    PushCombatVisualEvent({td::CombatVfxKind::SpecialistPitVortex, owner, enemy.id,
                        enemy.position, m_grid.CellCenter(dest), unit, 0.0F, 0.54F, 0,
                        static_cast<std::uint8_t>(skillRange ? td::CombatVisualEvent::kSkill : 0)});
                }
                InterruptExecute(enemy);
            }
            // 撞墙顿挫：必须有有效位移（travelCells >= 1），紧贴墙面原地推不触发。
            if (slamAllowed && blockedByWall && travelCells >= 1 &&
                enemy.wallSlam.TryTriggerSlamStun(static_cast<float>(enemy.ActiveWaveTime(m_waveClock)))) {
                const glm::vec3 impact = m_grid.CellCenter(dest) + unit * (m_grid.TileHalfWidth() - 0.035F) +
                                         glm::vec3{0, 0.23F, 0};
                PushCombatVisualEvent({td::CombatVfxKind::SpecialistWallSlam, owner, enemy.id,
                    impact, impact, -unit, 0.0F, 0.35F});
                ApplyDamage(enemy.id, DamageEvent{owner, base, 1.0F, DamageType::Physical,
                                                  DamageCause::DirectAttack, true});
                enemy.stunnedRemaining = 1.0F;
            }
        }
    };
    // 特种牵引：拉向正前第 1 格锚点，到达锚点即停（锚点是 Void 时允许地形杀）
    const auto pullToAnchor = [&](bool skillRange) {
        const TileCoord axis = ForwardStep(placement.facing);
        const TileCoord anchor{origin.x + axis.x, origin.z + axis.z};
        for (Enemy& enemy : m_enemies) {
            if (!enemy.CanAffectEnemy()) continue;
            if (!inRange(enemy, td::TowerMode::Specialist_Pull, skillRange)) continue;
            const auto cell = m_grid.WorldToCell(enemy.position);
            if (!cell || *cell == anchor) continue;
            const int dx = anchor.x - cell->x;
            const int dz = anchor.z - cell->z;
            if (dx == 0 && dz == 0) continue;
            const TileCoord next{cell->x + (dx > 0 ? 1 : (dx < 0 ? -1 : 0)),
                                 cell->z + (dz > 0 ? 1 : (dz < 0 ? -1 : 0))};
            if (!m_grid.Contains(next)) continue;
            const TileKind kind = m_grid.At(next).kind;
            const bool pit = kind == TileKind::Pit || kind == TileKind::Void;
            if (pit && enemy.pitImmune) continue;
            if (!pit && (FindTower(next) != nullptr || !WalkableForRecovery(next, std::nullopt))) continue;
            if (pit && HasPad(next)) continue;
            if (dx && dz) {
                const auto clear = [&](TileCoord side) {
                    return !FindTower(side) && WalkableForRecovery(side, std::nullopt);
                };
                if (!clear({next.x, cell->z}) || !clear({cell->x, next.z})) continue;
            }
            const glm::vec3 end = m_grid.CellCenter(next);
            const glm::vec3 delta = glm::abs(end - enemy.position);
            const float entry = 1.0F - m_grid.TileHalfWidth() / std::max(delta.x, delta.z);
            enemy.blockedBy.reset();
            enemy.blockedFeedback = 0.0F;
            enemy.forced = ForcedMotion{*cell, next, enemy.position, end,
                std::clamp(entry, 0.0F, 1.0F) * kDisplacementSeconds, 0.0F, pit, owner};
            if (pit) {
                PushCombatVisualEvent({td::CombatVfxKind::SpecialistPitVortex, owner, enemy.id,
                    enemy.position, end, {0, 1, 0}, 0.0F, 0.54F, 0,
                    static_cast<std::uint8_t>((skillRange ? td::CombatVisualEvent::kSkill : 0) |
                                              td::CombatVisualEvent::kVariant)});
            }
            InterruptExecute(enemy);
        }
    };
    const auto healTower = [&](Tower& target, int amount) {
        target.health = std::min(target.maxHealth, target.health + amount);
    };
    // 医疗白名单：只认友方防御塔（阻路箱/浮板没有 HP，敌人永不入选）。
    const auto lowestHpFriendly = [&]() -> Tower* {
        Tower* best = nullptr;
        float bestFraction = 2.0F;
        for (Tower& other : m_towers) {
            if (other.health >= other.maxHealth) continue;
            if (!td::IsTargetInTowerRange(td::TowerClass::Medic, td::TowerMode::Default,
                                          origin, facing, false, m_grid, base,
                                          TowerBase(other.placement.cell), 0.0F, false)) {
                continue;
            }
            const float fraction = static_cast<float>(other.health) / static_cast<float>(other.maxHealth);
            if (fraction < bestFraction) {
                bestFraction = fraction;
                best = &other;
            }
        }
        return best;
    };

    switch (tower.cls) {
        case td::TowerClass::Sniper: {
            // M3 三模式 + 超载：精准（3x4 / 攻速翻倍+破甲）、扇射（近宽扇形 / 5 目标+顿挫）、贯穿（6/9 格破甲）
            const bool overload = tower.combat.skillActive;
            const auto mode = td::EffectiveTowerMode(tower.cls,
                overload ? tower.combat.activeSkillMode : tower.combat.mode);
            const auto pushArrow = [&](Enemy& target, int dmg, td::SniperArrowKind kind,
                                       float ignore, float stunSec) {
                Projectile shot{BarrelTip(placement, m_grid), target.id, placement, dmg,
                                std::nullopt, base, DamageType::Physical};
                shot.armorIgnoreRatio = ignore;
                shot.onHitStunSec = stunSec;
                shot.arrowKind = kind;
                shot.arrowVisualId = ++m_nextArrowVisualId;
                Launch(tower, shot);
            };
            if (mode == td::TowerMode::Sniper_Pierce) {
                const TileCoord axis = ForwardStep(placement.facing);
                const glm::vec3 pierceDir{static_cast<float>(axis.x), 0.0F, static_cast<float>(axis.z)};
                const float ignore = overload ? 0.50F : 0.0F;
                const std::uint8_t pierceFlags = overload ? td::CombatVisualEvent::kSkill : 0;
                int hits = 0;
                float furthest = -std::numeric_limits<float>::infinity();
                glm::vec3 endpoint{0.0F};
                for (Enemy& enemy : m_enemies) {
                    if (hits >= 4) break;
                    if (!enemy.CanAffectEnemy()) continue;
                    if (!inRange(enemy, mode, overload)) continue;
                    const glm::vec3 rel = enemy.position - base;
                    const float proj = rel.x * static_cast<float>(axis.x) + rel.z * static_cast<float>(axis.z);
                    const glm::vec3 hitCenter = EnemyDisplayPosition(enemy) + glm::vec3{0.0F, kEnemyCenterHeight, 0.0F};
                    if (proj > furthest) {
                        furthest = proj;
                        endpoint = hitCenter;
                    }
                    PushCombatVisualEvent({td::CombatVfxKind::SniperPierceHit, owner, enemy.id,
                        hitCenter, hitCenter, pierceDir, 0.0F, 0.28F, static_cast<std::uint8_t>(hits), pierceFlags});
                    // 贯穿是瞬时穿刺，直接结算；护甲穿透按超载与否生效
                    ApplyDamage(enemy.id, DamageEvent{owner, base,
                                                      static_cast<float>(damage + 1),
                                                      DamageType::Physical,
                                                      DamageCause::DirectAttack, true, ignore});
                    ++hits;
                }
                if (hits > 0) {
                    const glm::vec3 muzzle = BarrelTip(placement, m_grid);
                    tower.attackVisual = {muzzle, endpoint, m_environment.AnimationTime()};
                    PushCombatVisualEvent({td::CombatVfxKind::SniperPierceBeam, owner, td::kInvalidEntity,
                        muzzle, endpoint, pierceDir, 0.0F, overload ? 0.38F : 0.30F, 0, pierceFlags});
                }
            } else if (mode == td::TowerMode::Sniper_Fan) {
                const int maxTargets = overload ? 5 : 3;
                int shots = 0;
                for (Enemy& enemy : m_enemies) {
                    if (shots >= maxTargets) break;
                    if (!enemy.CanAcquireEnemy()) continue;
                    if (!inRange(enemy, mode, overload)) continue;
                    const bool lowWeight = !enemy.isBossOrUnstoppable && EffectiveWeight(enemy) <= 1;
                    const float stun = (overload && lowWeight) ? 0.25F : 0.0F;
                    pushArrow(enemy, damage, td::SniperArrowKind::Triple, 0.0F, stun);
                    ++shots;
                }
            } else {
                Enemy* target = nullptr;
                for (Enemy& enemy : m_enemies) {
                    if (!enemy.CanAcquireEnemy()) continue;
                    if (!inRange(enemy, mode, overload)) continue;
                    if (!enemy.resonantMarked) continue;
                    target = &enemy;
                    break;
                }
                if (target == nullptr) {
                    target = nearest(mode, overload, true);
                }
                if (target != nullptr) {
                    pushArrow(*target, damage, td::SniperArrowKind::Single,
                              overload ? 0.35F : 0.0F, 0.0F);
                } else if (const auto* pillar = PrecisionPillar(tower)) {
                    Projectile shot{BarrelTip(placement, m_grid), 0, placement, damage,
                                    pillar->cell, base, DamageType::Physical};
                    shot.arrowKind = td::SniperArrowKind::Single;
                    shot.arrowVisualId = ++m_nextArrowVisualId;
                    Launch(tower, shot);
                }
            }
            break;
        }
        case td::TowerClass::Caster: {
            const auto mode = td::EffectiveTowerMode(tower.cls, tower.combat.mode);
            if (mode == td::TowerMode::Caster_Focus) {
                // 集火：同一目标连续命中叠层（0~5），2.5s 无命中逐层清空
                if (Enemy* target = nearest(mode, false, false)) {
                    tower.focusStacks = std::min(5, tower.focusStacks + 1);
                    tower.focusDecayRemaining = 2.5F;
                    fire(*target, damage + tower.focusStacks - 1, DamageType::Arts);
                }
            } else {
                int hits = 0;
                for (Enemy& enemy : m_enemies) {
                    if (hits >= 2) break;
                    if (!enemy.CanAcquireEnemy()) continue;
                    if (!inRange(enemy, mode, false)) continue;
                    fire(enemy, damage, DamageType::Arts);
                    ++hits;
                }
            }
            break;
        }
        case td::TowerClass::Guard: {
            if (!tower.combat.skillActive) break;
            cleave(td::TowerMode::Default, true, 4, damage, DamageType::Physical);
            const TileCoord step = ForwardStep(facing);
            const glm::vec3 dir{static_cast<float>(step.x), 0.0F, static_cast<float>(step.z)};
            PushCombatVisualEvent({td::CombatVfxKind::GuardSwordWave, owner, td::kInvalidEntity,
                base + dir * 0.42F + glm::vec3{0.0F, 0.54F, 0.0F},
                base + dir * 3.10F + glm::vec3{0.0F, 0.46F, 0.0F},
                dir, 0.0F, 0.30F, 0, td::CombatVisualEvent::kSkill});
            break;
        }
        case td::TowerClass::Defender:
            cleave(td::TowerMode::Default, false, 8, damage, DamageType::Physical);
            healTower(tower, 1);
            // M2: 每 2 次攻击额外蔓延一次禾田
            tower.goldenAttackCounter += 1;
            if (tower.goldenAttackCounter % 2 == 0) {
                SpreadGoldenTile(tower);
            }
            break;
        case td::TowerClass::Vanguard: {
            if (Enemy* target = nearest(td::TowerMode::Default, false, false)) {
                tower.attackVisual = {base, EnemyDisplayPosition(*target), m_environment.AnimationTime()};
                const auto impact = tower.attackVisual.to;
                const TileCoord step = ForwardStep(facing);
                const glm::vec3 dir{static_cast<float>(step.x), 0.0F, static_cast<float>(step.z)};
                PushCombatVisualEvent({td::CombatVfxKind::VanguardSlamWave, owner, target->id,
                    base, impact, dir, 0.0F, 0.36F});
                PushCombatVisualEvent({td::CombatVfxKind::SteedImpact, owner, target->id,
                    impact, impact, {0, 1, 0}, 0.0F, 0.30F}, td::kPhantomSteedTravelSec);
                damageEnemy(*target, damage, DamageType::Physical);
                // 幻影战马按攻击节奏就绪：每次攻击挂/刷新 8s 悬赏印记。
                target->bountyOwnerId = owner;
                target->bountyRemaining = kBountySeconds;
            }
            break;
        }
        case td::TowerClass::Medic:
            // 17f 触发帧处重新复核最低 HP% 友塔，期间被奶满会自动转向下一个。
            if (Tower* patient = lowestHpFriendly()) {
                std::uint8_t flags = tower.combat.skillActive ? td::CombatVisualEvent::kSkill : 0;
                if (patient->health * 5 < patient->maxHealth * 2) flags |= td::CombatVisualEvent::kCritical;
                RecordMedicBeam(tower, *patient, 0, flags);
                // M2 净化：每次有效治疗清 1 项可驱散状态（控制 -> DoT）
                bool cleansed = false;
                if (patient->effects.frozenRemaining > 0.0F) {
                    patient->effects.frozenRemaining = 0.0F;
                    cleansed = true;
                } else if (patient->burnRemaining > 0.0F) {
                    patient->CleanseBurn();
                    cleansed = true;
                }
                if (cleansed) {
                    PushCombatVisualEvent({td::CombatVfxKind::MedicCleanse, owner, patient->combat.id,
                        base, TowerBase(patient->placement.cell), {0, 1, 0}, 0.0F, 0.46F, 0,
                        static_cast<std::uint8_t>(tower.combat.skillActive ? td::CombatVisualEvent::kSkill : 0)});
                }
                healTower(*patient, OperatorStatsFor(tower.cls).heal);
                // M3：强化期同时刷新翡翠晶幕
                if (tower.combat.skillActive) {
                    patient->combat.emeraldVeilSec = 2.0F;
                }
            } else if (tower.combat.skillActive == false) {
                // M3 常态满血纯净化：只清 1 项，不治疗、不产 SP
                for (Tower& other : m_towers) {
                    if (other.health < other.maxHealth) continue;
                    if (!td::IsTargetInTowerRange(td::TowerClass::Medic, td::TowerMode::Default,
                                                  origin, facing, false, m_grid, base,
                                                  TowerBase(other.placement.cell), 0.0F, false)) {
                        continue;
                    }
                    bool cleansed = false;
                    if (other.effects.frozenRemaining > 0.0F) {
                        other.effects.frozenRemaining = 0.0F;
                        cleansed = true;
                    } else if (other.burnRemaining > 0.0F) {
                        other.CleanseBurn();
                        cleansed = true;
                    }
                    if (cleansed) {
                        RecordMedicBeam(tower, other, 0, td::CombatVisualEvent::kVariant);
                        PushCombatVisualEvent({td::CombatVfxKind::MedicCleanse, owner, other.combat.id,
                            base, TowerBase(other.placement.cell), {0, 1, 0}, 0.0F, 0.48F, 0,
                            td::CombatVisualEvent::kVariant});
                        break;
                    }
                }
            }
            break;
        case td::TowerClass::Supporter: {
            const auto mode = td::EffectiveTowerMode(tower.cls, tower.combat.mode);
            if (Enemy* target = nearest(mode, false, false)) {
                damageEnemy(*target, damage, DamageType::Arts);
                target->slowedRemaining = std::max(target->slowedRemaining, 1.5F);
                // M2 双刃祈愿：禁律 / 浮律整体绑定 4s（互斥覆盖，旧代价不残留）
                const td::PrayerMode prayer = mode == td::TowerMode::Supporter_Weightless
                    ? td::PrayerMode::Weightless : td::PrayerMode::Silence;
                ApplyPrayer(*target, prayer, 4.0F, owner);
                PushCombatVisualEvent({td::CombatVfxKind::SupporterAttackRipple, owner, target->id,
                    base, EnemyDisplayPosition(*target), {0, 1, 0}, 0.0F, 0.44F, 0,
                    static_cast<std::uint8_t>(prayer == td::PrayerMode::Weightless ? td::CombatVisualEvent::kVariant : 0)});
            }
            break;
        }
        case td::TowerClass::Specialist: {
            const auto mode = td::EffectiveTowerMode(tower.cls,
                specialistSkill ? tower.combat.activeSkillMode : tower.combat.mode);
            const TileCoord step = ForwardStep(facing);
            const glm::vec3 dir{static_cast<float>(step.x), 0.0F, static_cast<float>(step.z)};
            const TileCoord anchor{origin.x + step.x, origin.z + step.z};
            const glm::vec3 anchorPos = m_grid.Contains(anchor)
                ? m_grid.CellCenter(anchor) : (base + dir * m_grid.TileSize());
            const bool isPull = mode == td::TowerMode::Specialist_Pull;
            PushCombatVisualEvent({td::CombatVfxKind::SpecialistWindWave, owner, td::kInvalidEntity,
                base, isPull ? anchorPos : (base + dir * (specialistSkill ? 2.25F : 1.50F)),
                dir, 0.0F, specialistSkill ? 0.46F : 0.36F, 0,
                static_cast<std::uint8_t>((specialistSkill ? td::CombatVisualEvent::kSkill : 0) |
                                          (isPull ? td::CombatVisualEvent::kVariant : 0))});
            if (isPull) {
                pullToAnchor(specialistSkill);
            } else {
                pushAlongFacing(specialistSkill ? 2 : 1, true, specialistSkill);
            }
            break;
        }
        case td::TowerClass::Count:
            break;
    }
}

void Game::ResolveTowerSkillM1(Tower& tower) {
    const TileCoord origin = tower.placement.cell;
    const Facing facing = tower.placement.facing;
    const glm::vec3 base = TowerBase(origin);
    const auto owner = tower.combat.id;
    const auto inSkillRange = [&](const Enemy& enemy, td::TowerMode mode) {
        return td::IsTargetInTowerRange(tower.cls, mode, origin, facing, true, m_grid,
                                        base, enemy.position, kEnemyHalfWidth, enemy.isFlying);
    };
    const auto damageEnemy = [&](Enemy& enemy, int amount, DamageType type) {
        ApplyDamage(enemy.id, DamageEvent{owner, base, static_cast<float>(amount), type,
                                         DamageCause::DirectAttack, true});
    };

    switch (tower.cls) {
        case td::TowerClass::Guard: {
            // M3：拔刀横斩按开大瞬间的剑意比例缩放（baseDmg * (1 + 1.5 * ratio)）
            const float ratio = std::clamp(tower.combat.activeChargeRatio, 0.4F, 1.0F);
            const float scale = 1.0F + 1.5F * ratio;
            const int burst = std::max(1, static_cast<int>(std::lround(3.0F * scale)));
            for (Enemy& enemy : m_enemies) {
                if (!enemy.CanAffectEnemy()) continue;
                if (!inSkillRange(enemy, td::TowerMode::Default)) continue;
                damageEnemy(enemy, burst, DamageType::Physical);
            }
            const TileCoord step = ForwardStep(facing);
            const glm::vec3 dir{static_cast<float>(step.x), 0.0F, static_cast<float>(step.z)};
            const std::uint8_t flags = static_cast<std::uint8_t>(td::CombatVisualEvent::kSkill |
                (ratio >= 0.99F ? td::CombatVisualEvent::kCritical : 0));
            PushCombatVisualEvent({td::CombatVfxKind::GuardSkillBurst, owner, td::kInvalidEntity,
                base + glm::vec3{0.0F, 0.58F, 0.0F},
                base + dir * 2.65F + glm::vec3{0.0F, 0.50F, 0.0F},
                {dir.x, ratio, dir.z}, 0.0F, 0.42F, 0, flags});
            break;
        }
        case td::TowerClass::Medic: {
            // M3 群抬 + 全净化 + 翡翠晶幕（2.0s，不叠加，只看 presence）
            const TileCoord step = ForwardStep(facing);
            PushCombatVisualEvent({td::CombatVfxKind::MedicSkillBurst, owner, td::kInvalidEntity,
                base, base, {static_cast<float>(step.x), 0.0F, static_cast<float>(step.z)},
                0.0F, 0.58F, 0, td::CombatVisualEvent::kSkill});
            struct Recipient { const Tower* tower = nullptr; int priorHealth = 0; };
            std::array<Recipient, 3> recipients{};
            for (Tower& other : m_towers) {
                if (!td::IsTargetInTowerRange(td::TowerClass::Medic, td::TowerMode::Default,
                                              origin, facing, true, m_grid, base,
                                              TowerBase(other.placement.cell), 0.0F, false)) {
                    continue;
                }
                Recipient candidate{&other, other.health};
                for (auto& recipient : recipients) {
                    if (candidate.tower && (!recipient.tower ||
                        candidate.priorHealth * recipient.tower->maxHealth <
                        recipient.priorHealth * candidate.tower->maxHealth)) {
                        std::swap(candidate, recipient);
                    }
                }
                const bool hadDebuff = other.effects.frozenRemaining > 0.0F || other.burnRemaining > 0.0F;
                if (other.health < other.maxHealth) {
                    other.health = std::min(other.maxHealth, other.health + OperatorStatsFor(tower.cls).skillHeal);
                }
                other.effects.frozenRemaining = 0.0F;
                other.CleanseBurn();
                other.combat.emeraldVeilSec = 2.0F;
                if (hadDebuff) {
                    PushCombatVisualEvent({td::CombatVfxKind::MedicCleanse, owner, other.combat.id,
                        base, TowerBase(other.placement.cell), {0, 1, 0}, 0.0F, 0.50F, 0,
                        td::CombatVisualEvent::kSkill});
                }
            }
            for (std::size_t i = 0; i < recipients.size(); ++i) {
                const auto& recipient = recipients[i];
                if (!recipient.tower) break;
                const auto flags = static_cast<std::uint8_t>(td::CombatVisualEvent::kSkill |
                    (recipient.priorHealth * 5 < recipient.tower->maxHealth * 2 ? td::CombatVisualEvent::kCritical : 0));
                RecordMedicBeam(tower, *recipient.tower, static_cast<std::uint8_t>(i), flags);
            }
            break;
        }
        case td::TowerClass::Sniper: {
            const auto mode = td::EffectiveTowerMode(tower.cls, tower.combat.activeSkillMode);
            Enemy* best = nullptr;
            float bestDistance = -1.0F;
            for (Enemy& enemy : m_enemies) {
                if (!enemy.CanAcquireEnemy()) continue;
                if (!inSkillRange(enemy, mode)) continue;
                const glm::vec3 delta = enemy.position - base;
                const float d2 = delta.x * delta.x + delta.z * delta.z;
                if (d2 > bestDistance) {
                    bestDistance = d2;
                    best = &enemy;
                }
            }
            if (best != nullptr) {
                Projectile shot{BarrelTip(tower.placement, m_grid), best->id, tower.placement,
                                4, std::nullopt, base, DamageType::Physical};
                shot.arrowVisualId = ++m_nextArrowVisualId;
                if (mode == td::TowerMode::Sniper_Fan) {
                    shot.arrowKind = td::SniperArrowKind::Triple;
                } else if (mode == td::TowerMode::Sniper_Pierce) {
                    shot.arrowKind = td::SniperArrowKind::Charged;
                }
                Launch(tower, shot, true);
            }
            break;
        }
        case td::TowerClass::Caster: {
            const auto mode = td::EffectiveTowerMode(tower.cls, tower.combat.activeSkillMode);
            const std::uint8_t beamFlags = static_cast<std::uint8_t>(td::CombatVisualEvent::kSkill |
                (mode == td::TowerMode::Caster_Focus ? td::CombatVisualEvent::kVariant : 0));
            int hits = 0;
            for (Enemy& enemy : m_enemies) {
                if (hits >= 3) break;
                if (!enemy.CanAcquireEnemy()) continue;
                if (!inSkillRange(enemy, mode)) continue;
                PushCombatVisualEvent({td::CombatVfxKind::CasterSkillBeam, owner, enemy.id,
                    base + glm::vec3{0, 1.2F, 0},
                    EnemyDisplayPosition(enemy) + glm::vec3{0, kEnemyCenterHeight, 0},
                    {0, 1, 0}, 0.0F, 0.28F, static_cast<std::uint8_t>(hits), beamFlags});
                damageEnemy(enemy, 3, DamageType::Arts);
                ++hits;
            }
            break;
        }
        case td::TowerClass::Defender:
            // 自身中心 3x3 (|Δy| <= 1.0F) 伤害 + 友方塔（含自身）群奶 +3
            PushCombatVisualEvent({td::CombatVfxKind::DefenderSkillWave, owner, td::kInvalidEntity,
                base, base, {0, 1, 0}, 0.0F, 0.62F, 0, td::CombatVisualEvent::kSkill});
            for (Enemy& enemy : m_enemies) {
                if (!enemy.CanAffectEnemy()) continue;
                if (!inSkillRange(enemy, td::TowerMode::Default)) continue;
                damageEnemy(enemy, 3, DamageType::Physical);
            }
            for (Tower& other : m_towers) {
                if (!td::IsTargetInTowerRange(td::TowerClass::Defender, td::TowerMode::Default,
                                              origin, facing, true, m_grid, base,
                                              TowerBase(other.placement.cell), 0.0F, false)) {
                    continue;
                }
                other.health = std::min(other.maxHealth, other.health + 3);
                PushCombatVisualEvent({td::CombatVfxKind::DefenderHealPulse, owner, other.combat.id,
                    base, TowerBase(other.placement.cell), {0, 1, 0}, 0.0F, 0.56F, 0,
                    td::CombatVisualEvent::kSkill});
            }
            break;
        case td::TowerClass::Vanguard: {
            static_assert(StampedeHorse::kMaxPathCells == td::kMaxVanguardStampedeCells);
            // M3 千骑：立刻 +3 费，并沿 FillVanguardStampedeCells 道路按 0.35s 间隔放出 4 匹穿透战马
            m_cost = std::min(kMaxCost, m_cost + 3);
            m_costProgress = m_cost == kMaxCost ? 0.0 : m_costProgress;
            ++m_vanguardCostPulseSeq;
            m_vanguardCostPulseSimTime = SimTime();
            const TileCoord facingStep = ForwardStep(facing);
            PushCombatVisualEvent({td::CombatVfxKind::VanguardSkillCall, owner, td::kInvalidEntity,
                base, base + glm::vec3{0.0F, 1.38F, 0.0F},
                {static_cast<float>(facingStep.x), 0.0F, static_cast<float>(facingStep.z)},
                0.0F, 0.72F, 0, td::CombatVisualEvent::kSkill});
            std::array<TileCoord, StampedeHorse::kMaxPathCells> road{};
            const std::size_t roadLen = td::FillVanguardStampedeCells(
                origin, facing, m_grid, road.data(), road.size());
            if (roadLen > 0) {
                const auto slot = std::find_if(m_steedGroups.begin(), m_steedGroups.end(),
                    [](const StampedeGroup& g) { return g.remaining == 0; });
                if (slot == m_steedGroups.end() || !m_nextStampedeId)
                    throw std::logic_error("stampede group capacity exhausted");
                const auto group = static_cast<std::uint16_t>(slot - m_steedGroups.begin());
                const std::uint32_t sid = m_nextStampedeId++;
                *slot = {sid, 4};
                const auto words = (m_capacity.maxEnemies + 63) / 64;
                std::fill_n(m_steedHits.begin() + group * words, words, std::uint64_t{0});
                const TileCoord firstAxis{road[0].x - origin.x, road[0].z - origin.z};
                for (int i = 0; i < 4; ++i) {
                    StampedeHorse horse;
                    horse.cell = origin;
                    horse.prevCell = origin;
                    horse.axis = firstAxis;
                    horse.delay = 0.35F * static_cast<float>(i);
                    horse.step = 0;
                    horse.sid = sid;
                    horse.group = group;
                    horse.ownerId = owner;
                    horse.alive = true;
                    horse.path = road;
                    horse.pathLen = static_cast<std::uint8_t>(roadLen);
                    horse.horseIndex = static_cast<std::uint8_t>(i);
                    CheckedPush(m_stampedes, horse);
                }
            }
            tower.bountyCooldown = 0.0F;
            break;
        }
        case td::TowerClass::Supporter: {
            const auto mode = td::EffectiveTowerMode(tower.cls, tower.combat.activeSkillMode);
            for (Enemy& enemy : m_enemies) {
                if (!enemy.CanAffectEnemy()) continue;
                if (!inSkillRange(enemy, mode)) continue; // 全图凛冬：isGlobal == true
                damageEnemy(enemy, 2, DamageType::Arts);
                enemy.slowedRemaining = std::max(enemy.slowedRemaining, 3.0F);
            }
            break;
        }
        case td::TowerClass::Specialist: {
            // M3：技能 = 自身中心 3x3 强牵引 / 两格强推；复用 ResolveTowerAttackM1(tower, true)
            ResolveTowerAttackM1(tower, true);
            const auto mode = td::EffectiveTowerMode(tower.cls, tower.combat.activeSkillMode);
            if (mode == td::TowerMode::Specialist_Pull) {
                // 强牵引只对本次真正产生位移的非霸体敌施加 0.8s 眩晕
                for (Enemy& enemy : m_enemies) {
                    if (!enemy.CanAffectEnemy() || enemy.isBossOrUnstoppable) continue;
                    if (enemy.forced && enemy.forced->ownerId == owner && enemy.forced->elapsed == 0.0F) {
                        enemy.stunnedRemaining = std::max(enemy.stunnedRemaining, 0.8F);
                    }
                }
            }
            break;
        }
        case td::TowerClass::Count:
            break;
    }
}

void Game::AwardTowerBounty(Enemy& enemy) {
    if (!enemy.HasBounty()) {
        return;
    }
    enemy.bountyOwnerId = 0;
    enemy.bountyRemaining = 0.0F;
    if (m_cost < kMaxCost) {
        m_cost = std::min(kMaxCost, m_cost + kBountyReward);
        SetTerrainNotice("Phantom horse bounty claimed");
    }
    // M2：悬赏兑现同时对正在冷却的 8 职业各减 1.0s（单轮上限 4.0s）
    ReduceM1RedeployOnBounty();
}
