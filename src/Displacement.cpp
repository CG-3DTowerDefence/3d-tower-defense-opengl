#include "Game.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace {

constexpr std::array<TileCoord, 4> kSteps{{{1, 0}, {0, -1}, {0, 1}, {-1, 0}}};

TileCoord Offset(TileCoord cell, TileCoord step) {
    return {cell.x + step.x, cell.z + step.z};
}

} // namespace

int Game::EffectiveWeight(const Enemy& enemy) const {
    if (enemy.baseWeight <= 0) return 0;
    if (enemy.baseWeight >= 3) {
        return enemy.baseWeight;
    }
    const int demoReduction = m_demoLightening && enemy.baseWeight == 2 ? 1 : 0;
    return std::max(1, enemy.baseWeight - std::max(demoReduction, enemy.weightReduction));
}

bool Game::SetEnemyWeightReduction(std::uint32_t id, int reduction) {
    const auto found = std::find_if(m_enemies.begin(), m_enemies.end(),
        [id](const Enemy& enemy) { return enemy.id == id; });
    if (found == m_enemies.end()) {
        return false;
    }
    // Batch 1 now allows weight 0, so upper bound must never fall below the lower bound.
    found->weightReduction = std::clamp(reduction, 0, std::max(0, found->baseWeight - 1));
    return true;
}

bool Game::WalkableForRecovery(TileCoord cell, std::optional<TileCoord> blocked) const {
    if (!m_grid.Contains(cell) || blocked == cell || HasBox(cell) || HasBreachableRock(cell) || HasRock(cell) ||
        HasPad(cell) || FindPillar(cell)) {
        return false;
    }
    const auto kind = m_grid.At(cell).kind;
    return IsDisplacementSurface(kind);
}

std::optional<TileCoord> Game::NextEnemyCell(TileCoord cell, const RouteField& routes,
                                            std::optional<TileCoord> blocked) const {
    if (!m_grid.Contains(cell) || blocked == cell) {
        return std::nullopt;
    }
    if (IsGroundWalkable(m_grid.At(cell).kind)) {
        return routes.Next(cell);
    }
    if (!WalkableForRecovery(cell, blocked)) {
        return std::nullopt;
    }

    // Only displaced enemies may look for a return through open, same-height terrain.
    struct Step {
        TileCoord cell;
        TileCoord first;
    };
    const int width = m_grid.CellsX();
    const auto index = [width](TileCoord c) { return static_cast<std::size_t>(c.z) * width + c.x; };
    std::array<bool, CombatCapacityPlan::gridLimit> visited{};
    std::array<Step, CombatCapacityPlan::gridLimit> queue;
    std::size_t count = 0;
    queue.at(count++) = {cell, cell};
    visited[index(cell)] = true;
    const float height = m_grid.At(cell).height;
    for (std::size_t i = 0; i < count; ++i) {
        const auto node = queue[i];
        for (const auto direction : kSteps) {
            const auto next = Offset(node.cell, direction);
            if (!m_grid.Contains(next) || blocked == next || visited[index(next)] ||
                m_grid.At(next).height != height) {
                continue;
            }
            const auto first = node.cell == cell ? next : node.first;
            if (routes.ReachesGoal(next)) {
                return first;
            }
            if (!IsGroundWalkable(m_grid.At(next).kind) && WalkableForRecovery(next, blocked)) {
                visited[index(next)] = true;
                queue.at(count++) = {next, first};
            }
        }
    }
    return std::nullopt;
}

bool Game::CanRejoinRoute(TileCoord cell, const RouteField& routes, std::optional<TileCoord> blocked) const {
    return blocked != cell && (routes.ReachesGoal(cell) || NextEnemyCell(cell, routes, blocked).has_value());
}

// Closed segment vs. cell slabs. A corner contact reserves both side cells.
bool Game::SweepsCell(const Enemy& enemy, TileCoord cell) const {
    if (!enemy.forced) return false;
    const auto center = m_grid.CellCenter(cell);
    const auto start = enemy.position - center;
    const auto delta = enemy.forced->end - enemy.position;
    const float half = 0.5F * m_grid.TileSize() + 1e-5F;
    float first = 0, last = 1;
    for (const int axis : {0, 2}) {
        if (std::abs(delta[axis]) < 1e-6F) {
            if (std::abs(start[axis]) > half) return false;
            continue;
        }
        const float a = (-half - start[axis]) / delta[axis];
        const float b = (half - start[axis]) / delta[axis];
        first = std::max(first, std::min(a, b));
        last = std::min(last, std::max(a, b));
    }
    return first <= last;
}

bool Game::EnemyOverlaps(TileCoord cell, float halfWidth) const {
    const glm::vec3 center = m_grid.CellCenter(cell);
    const float clearance = halfWidth + kEnemyHalfWidth;
    return std::any_of(m_enemies.begin(), m_enemies.end(), [&](const Enemy& enemy) {
        if (enemy.inStasis || enemy.isFlying || enemy.IsAirdropping()) {
            return false;
        }
        const glm::vec3 offset = glm::abs(enemy.position - center);
        return m_grid.WorldToCell(enemy.position) == cell ||
               (offset.x < clearance && offset.z < clearance) ||
               SweepsCell(enemy, cell);
    });
}

Game::Displacement Game::TryDisplaceEnemy(std::uint32_t id, TileCoord direction, td::TowerInstanceId owner) {
    if (m_phase != Phase::Wave ||
        std::find(kSteps.begin(), kSteps.end(), direction) == kSteps.end()) {
        return Displacement::Unavailable;
    }
    const auto found = std::find_if(m_enemies.begin(), m_enemies.end(),
        [id](const Enemy& enemy) { return enemy.id == id; });
    if (found == m_enemies.end() || found->inStasis || found->forced || found->health <= 0 || found->isFlying || found->IsAirdropping()) {
        return Displacement::Unavailable;
    }
    auto& enemy = *found;
    const auto deny = [&](Displacement reason) {
        enemy.blockedFeedback = 0.32F;
        return reason;
    };
    if (EffectiveWeight(enemy) > 1) {
        return deny(Displacement::TooHeavy);
    }
    const auto source = m_grid.WorldToCell(enemy.position);
    if (!source) {
        return Displacement::Unavailable;
    }
    const TileCoord destination = Offset(*source, direction);
    if (!m_grid.Contains(destination)) {
        return deny(Displacement::Blocked);
    }
    const TileKind destKind = m_grid.At(destination).kind;
    const bool pit = destKind == TileKind::Pit || destKind == TileKind::Void;
    if (pit && enemy.pitImmune) {
        return deny(Displacement::PitImmune);
    }
    if ((pit && HasPad(destination)) ||
        (!pit && (FindTower(destination) || !WalkableForRecovery(destination, std::nullopt) ||
                  m_grid.At(destination).height != m_grid.At(*source).height ||
                  !CanRejoinRoute(destination, m_routes)))) {
        return deny(Displacement::Blocked);
    }

    const glm::vec3 unit{static_cast<float>(direction.x), 0.0F, static_cast<float>(direction.z)};
    const float size = m_grid.TileSize();
    const float portion = 0.5F - glm::dot(enemy.position - m_grid.CellCenter(*source), unit) / size;
    const float entry = std::clamp(portion, 0.0F, 1.0F) * kDisplacementSeconds;
    enemy.blockedBy.reset();
    enemy.forced = ForcedMotion{*source, destination, enemy.position, enemy.position + unit * size,
                                entry, 0.0F, pit, owner};
    enemy.blockedFeedback = 0.0F;
    // Batch 2: a real displacement breaks an in-flight execution charge.
    InterruptExecute(enemy);
    return Displacement::Moved;
}

float Game::AdvanceForcedMotion(Enemy& enemy, float remaining) {
    auto& motion = *enemy.forced;
    const float endTime = motion.intoPit ? motion.entryTime : kDisplacementSeconds;
    const float toEnd = endTime - motion.elapsed;
    const bool finished = remaining >= toEnd;
    const float used = finished ? toEnd : remaining;
    // Integrate each crossed floor separately. Two-cell pushes and diagonal
    // pulls can cross two boundaries in a single motion.
    const float until = motion.elapsed + used;
    TileCoord cell = motion.source;
    const glm::vec3 delta = motion.end - motion.start;
    float cursor = motion.elapsed;
    const int dx = motion.destination.x - cell.x;
    const int dz = motion.destination.z - cell.z;
    const TileCoord step{(dx > 0) - (dx < 0), (dz > 0) - (dz < 0)};
    for (int i = 0; i < 2 && cell != motion.destination; ++i) {
        const auto center = m_grid.CellCenter(cell);
        const auto boundary = [&](float base, float start, float change, int direction) {
            return (base + static_cast<float>(direction) * m_grid.TileHalfWidth() - start)
                / change * kDisplacementSeconds;
        };
        const float tx = cell.x == motion.destination.x ? 2.0F : boundary(center.x, motion.start.x, delta.x, step.x);
        const float tz = cell.z == motion.destination.z ? 2.0F : boundary(center.z, motion.start.z, delta.z, step.z);
        const float crossing = std::min(tx, tz);
        const float stop = std::clamp(crossing, cursor, until);
        if (stop > cursor && enemy.health > 0) AdvanceEnemyFloor(enemy, m_grid.At(cell).effect, stop - cursor);
        cursor = stop;
        if (tx <= tz) cell.x += step.x;
        if (tz <= tx) cell.z += step.z;
    }
    if (until > cursor && enemy.health > 0 && !motion.intoPit)
        AdvanceEnemyFloor(enemy, m_grid.At(motion.destination).effect, until - cursor);
    motion.elapsed = finished ? endTime : motion.elapsed + used;
    enemy.position = glm::mix(motion.start, motion.end, motion.elapsed / kDisplacementSeconds);
    if (finished) {
        if (motion.intoPit && enemy.health > 0) {
            CheckedPush(m_fallingEnemies, {enemy.position, m_grid.CellCenter(motion.destination)});
            enemy.health = 0;
            enemy.remainingHits = 0;
            // Batch 1: falling into a pit / void never fires a death rattle.
            // Batch 3: a carrier takes its whole load down with it.
            enemy.lastDamageOwnerId = enemy.killingOwnerId = motion.ownerId;
            enemy.lastDeathCause = DamageCause::VoidKill;
            KillCarrierPassengers(enemy, DamageCause::VoidKill);
        }
        enemy.movementTarget = motion.destination;
        enemy.forced.reset();
    }
    return remaining - used;
}

void Game::TryTowerDisplacement(Tower& tower, float deltaSeconds) {
    const int sign = StatsOf(tower.placement.preset).displacementSign;
    if (sign == 0) {
        return;
    }
    tower.skillCooldown = std::max(0.0F, tower.skillCooldown - deltaSeconds);
    if (tower.skillCooldown > 0.0F) {
        return;
    }
    const glm::vec3 base = TowerBase(tower.placement.cell);
    const Enemy* target = nullptr;
    float best = std::numeric_limits<float>::infinity();
    for (const auto& enemy : m_enemies) {
        if (enemy.CanAffectEnemy() && !enemy.forced && CoversEnemy(tower.placement, enemy)) {
            const glm::vec3 delta = enemy.position - base;
            const float distance = glm::dot(delta, delta);
            if (distance < best) {
                target = &enemy;
                best = distance;
            }
        }
    }
    if (target) {
        const auto step = ForwardStep(tower.placement.facing);
        TryDisplaceEnemy(target->id, {sign * step.x, sign * step.z}, tower.combat.id);
        tower.skillCooldown = kDisplacementCooldown;
    }
}
