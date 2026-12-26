#include "Game.h"
#include "LevelMap.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

constexpr float kOriginiumTickSeconds = 1.0F;

bool Contains(const std::vector<TileCoord>& cells, TileCoord cell) {
    return std::find(cells.begin(), cells.end(), cell) != cells.end();
}

int PeriodicTicks(double& progress, float seconds, float period, int limit) {
    progress += seconds;
    const double ticks = std::floor(progress / period);
    progress = std::fmod(progress, period);
    return static_cast<int>(std::min(ticks, static_cast<double>(limit)));
}

} // namespace

TileEffect Game::EnemyFloor(const Enemy& enemy) const {
    if (enemy.inStasis || enemy.isFlying || enemy.IsAirdropping()) {
        return TileEffect::None;
    }
    const auto cell = m_grid.WorldToCell(enemy.position);
    return cell ? m_grid.At(*cell).effect : TileEffect::None;
}

int Game::EnemyAttack(const Enemy& enemy) const {
    const int base = enemy.customAttack > 0 ? enemy.customAttack : 1;
    return base + (EnemyFloor(enemy) == TileEffect::Originium ? 1 : 0);
}

TileEffect Game::TowerFloor(const Tower& tower) const {
    return tower.onPad ? TileEffect::None : m_grid.At(tower.placement.cell).effect;
}

int Game::TowerAttack(const Tower& tower) const {
    return StatsOf(tower.placement.preset).damage +
           (TowerFloor(tower) == TileEffect::Originium ? 1 : 0);
}

bool Game::CanTowerAct(const Tower& tower) const {
    return !tower.IsFrozen() && !tower.IsStunned();
}

bool Game::IsTowerSubmerged(const Tower& tower) const {
    return !tower.onPad && IsFlooded(tower.placement.cell);
}

void Game::AdvanceEnemyFloor(Enemy& enemy, TileEffect effect, float seconds) {
    if (enemy.inStasis || enemy.isFlying || enemy.IsAirdropping() || enemy.health <= 0) return;
    auto& remaining = enemy.originiumTickRemaining;
    if (remaining < 0) {
        if (effect != TileEffect::Originium) return;
        remaining = kEnemyOriginiumFirstTick;
    }
    remaining -= seconds;
    while (remaining <= 1e-6F && enemy.health > 0) {
        remaining = std::min(kOriginiumTickSeconds, remaining + kOriginiumTickSeconds);
        if (ApplyDamage(enemy, {0, enemy.position, 1.0F, DamageType::True, DamageCause::DotTick, true})) {
            PushCombatVisualEvent({td::CombatVfxKind::EnemyOriginiumTick, td::kInvalidEntity,
                                   static_cast<td::EntityId>(enemy.id), EnemyDisplayPosition(enemy),
                                   enemy.position, {0.0F, 1.0F, 0.0F}, 0.0F, 0.42F, 0,
                                   enemy.IsFrozen() ? td::CombatVisualEvent::kVariant : std::uint8_t{0}});
        }
    }
}

void Game::AdvanceTowerFloor(Tower& tower, float seconds) {
    switch (TowerFloor(tower)) {
        case TileEffect::Originium:
            tower.health -= PeriodicTicks(tower.tileTick, seconds, kOriginiumTickSeconds, tower.health - 1);
            break;
        case TileEffect::Heal:
            tower.health += PeriodicTicks(tower.tileTick, seconds, 1.0F, tower.maxHealth - tower.health);
            break;
        default:
            tower.tileTick = 0.0F;
            break;
    }
}

void Game::AdvanceHealingInStorm(Tower& tower, float seconds) {
    const bool healFirst = tower.tileTick >= tower.effects.stormTickProgress;
    const double healTime = tower.tileTick + seconds;
    const double stormTime = tower.effects.stormTickProgress + seconds;
    const double heals = std::floor(healTime);
    const double hits = std::floor(stormTime);
    tower.tileTick = healTime - heals;
    tower.effects.stormTickProgress = stormTime - hits;
    const auto heal = [&] { tower.health = std::min(tower.maxHealth, tower.health + 1); };
    const auto hit = [&] { tower.health = std::max(1, tower.health - 1); };
    // Both effects tick once a second. Repeating a pair has the same result after its first clamp.
    if (heals > 0.0 && hits > 0.0) {
        if (healFirst) {
            heal();
            hit();
        } else {
            hit();
            heal();
        }
    }
    if (heals > hits) {
        heal();
    } else if (hits > heals) {
        hit();
    }
}

bool Game::HasPad(TileCoord cell) const { return Contains(m_pads, cell); }
bool Game::HasRock(TileCoord cell) const { return Contains(m_rocks, cell); }

Game::StructureOccupancy Game::StructuresAt(TileCoord cell) const {
    return {FindTower(cell) || HasBox(cell) || HasBreachableRock(cell) || HasRock(cell) || FindPillar(cell), HasPad(cell)};
}

const Game::Pillar* Game::FindPillar(TileCoord cell) const {
    const auto pillar = std::find_if(m_pillars.begin(), m_pillars.end(),
        [cell](const Pillar& candidate) { return candidate.cell == cell && !candidate.collapsed; });
    return pillar == m_pillars.end() ? nullptr : &*pillar;
}

float Game::PadHeight() const { return m_environment.WaterHeight() + 0.13F; }

glm::vec3 Game::TowerBase(TileCoord cell) const {
    auto base = m_grid.CellCenter(cell);
    if (HasPad(cell)) {
        base.y = PadHeight();
    }
    return base;
}

bool Game::PadStillAfloat(TileCoord cell) const {
    // Pits use the surrounding ground as their tide threshold.
    return m_environment.State() == EnvironmentState::Tide &&
           m_environment.WaterHeight() > std::max(0.0F, m_grid.At(cell).height);
}

Game::Placement Game::PadAvailability() const {
    if (m_phase == Phase::Victory || m_phase == Phase::Defeat) {
        return Placement::GameOver;
    }
    return m_environment.State() == EnvironmentState::Tide &&
           m_environment.Tide() == TideDirection::Rising && m_environment.WaterHeight() > 0.0F
        ? Placement::Allowed : Placement::WaterRequired;
}

Game::Placement Game::CheckPadPlacement(TileCoord cell) const {
    const auto availability = PadAvailability();
    if (availability != Placement::Allowed) {
        return availability;
    }
    if (!m_grid.Contains(cell)) {
        return Placement::OutsideMap;
    }
    if (StructuresAt(cell).Any()) {
        return Placement::Occupied;
    }
    const auto kind = m_grid.At(cell).kind;
    const bool road = kind == TileKind::Path;
    if (kind != TileKind::Build && kind != TileKind::Ground && kind != TileKind::Pit && !road) {
        return Placement::PadSiteRequired;
    }
    if (!PadStillAfloat(cell)) {
        return Placement::WaterRequired;
    }
    if (road) {
        // The pad floats above this route and leaves it open to walking enemies.
        return Placement::Allowed;
    }
    if (EnemyOverlaps(cell, kPadHalfWidth)) {
        return Placement::EnemyOccupied;
    }
    return RoutesAreSafe(m_routes, cell) ? Placement::Allowed : Placement::RouteBlocked;
}

Game::Placement Game::PlacePad(TileCoord cell) {
    const auto result = CheckPadPlacement(cell);
    if (result == Placement::Allowed) {
        CheckedPush(m_pads, cell);
    }
    return result;
}

bool Game::ResolvePitFall(TileCoord towerCell, TileCoord destination) {
    if (!m_grid.Contains(destination)) {
        return false;
    }
    const TileKind destKind = m_grid.At(destination).kind;
    if ((destKind != TileKind::Pit && destKind != TileKind::Void) ||
        !RemoveTowerAt(towerCell)) {
        return false;
    }
    SetTerrainNotice("Tower fell into a pit");
    return true;
}

void Game::ResolvePads() {
    // Resolve the occupant before erasing the pad. Tower positions are keyed by cell.
    m_pads.erase(std::remove_if(m_pads.begin(), m_pads.end(), [this](TileCoord cell) {
        if (PadStillAfloat(cell)) {
            return false;
        }
        auto tower = std::find_if(m_towers.begin(), m_towers.end(),
            [cell](const Tower& candidate) { return candidate.placement.cell == cell; });
        if (tower != m_towers.end()) {
            const auto kind = m_grid.At(cell).kind;
            if (kind == TileKind::Build || kind == TileKind::Path) {
                tower->onPad = false;
                tower->landedFromPad = true;
                SetTerrainNotice("Tower landed safely from the float pad");
            } else if (!ResolvePitFall(cell, cell)) {
                RemoveTowerAt(cell);
                SetTerrainNotice("Float pad vanished | Tower had no footing");
            }
        }
        return true;
    }), m_pads.end());
}

std::optional<TileCoord> Game::LandingCell(TileCoord origin, const RouteField& routes,
                                           std::optional<TileCoord> blocked) const {
    // Breadth first by Manhattan radius, stable row/column tie break.
    const auto valid = [&](TileCoord c) {
        return m_grid.Contains(c) && c != blocked && CanAirdrop(m_grid.At(c).kind) &&
               std::abs(m_grid.At(c).height - m_grid.At(origin).height) <= 0.35F &&
               !HasBreachableRock(c) && !HasBox(c) && !HasRock(c) && !FindPillar(c) &&
               routes.ReachesGoal(c);
    };
    if (valid(origin)) return origin;
    std::optional<TileCoord> best;
    int distance = m_grid.CellsX() + m_grid.CellsZ();
    for (int z = 0; z < m_grid.CellsZ(); ++z) {
        for (int x = 0; x < m_grid.CellsX(); ++x) {
            const int d = std::abs(x - origin.x) + std::abs(z - origin.z);
            if (d < distance && valid({x,z})) {
                distance = d;
                best = TileCoord{x,z};
            }
        }
    }
    return best;
}

bool Game::RoutesAreSafe(const RouteField& routes, std::optional<TileCoord> blocked) const {
    if (!CarrierRoutesSafe(blocked)) return false;
    for (const auto& wave : m_effectiveWaves)
        for (const auto& g : wave.groups)
            if (g.spawnType == SpawnSourceType::Airdrop && !LandingCell(g.dropCell, routes, blocked))
                return false;
    const auto& spawns = GroundSpawns();
    for (const auto spawn : spawns) {
        if (!routes.ReachesGoal(spawn)) {
            return false;
        }
    }
    return std::all_of(m_enemies.begin(), m_enemies.end(), [&](const Enemy& enemy) {
        if (enemy.inStasis || enemy.isFlying || enemy.IsAirdropping()) {
            return true;
        }
        const auto cell = m_grid.WorldToCell(enemy.position);
        return cell && (!blocked || !SweepsCell(enemy, *blocked)) && CanRejoinRoute(*cell, routes, blocked) &&
               (!enemy.forced || enemy.forced->intoPit ||
                CanRejoinRoute(enemy.forced->destination, routes, blocked));
    });
}

bool Game::RemoveRock(TileCoord cell) {
    if (m_phase == Phase::Victory || m_phase == Phase::Defeat || !HasRock(cell)) {
        return false;
    }
    m_rocks.erase(std::find(m_rocks.begin(), m_rocks.end(), cell));
    RefreshRouteFields();
    m_terrainNoticeTime = 0.0F;
    return true;
}

TileCoord Game::PillarSweepCell(const Pillar& pillar, int distance) {
    const auto step = pillar.fallStep.value_or(TileCoord{});
    return {pillar.cell.x + step.x * distance, pillar.cell.z + step.z * distance};
}

void Game::HitPillar(TileCoord cell, const Projectile& shot) {
    const auto pillar = std::find_if(m_pillars.begin(), m_pillars.end(),
        [cell](const Pillar& item) { return item.cell == cell && !item.collapsed; });
    if (pillar == m_pillars.end() || pillar->fallStep) {
        return;
    }
    pillar->hitFlashRemaining = kHitFlashSeconds;
    const glm::vec3 pillarCenter = m_grid.CellCenter(cell);
    const glm::vec3 shotDelta = pillarCenter - shot.originPos;
    const float shotLen2 = shotDelta.x * shotDelta.x + shotDelta.z * shotDelta.z;
    const glm::vec3 hitDir = shotLen2 > 1.0e-6F
        ? glm::vec3{shotDelta.x, 0.0F, shotDelta.z} * (1.0F / std::sqrt(shotLen2))
        : glm::vec3{0.0F, 0.0F, 1.0F};
    if (pillar->health > 0) {
        pillar->health = std::max(0, pillar->health - shot.damage);
        const bool unstable = pillar->health == 0;
        PushCombatVisualEvent({td::CombatVfxKind::ObstacleHit, shot.damageOwnerId, td::kInvalidEntity,
                               pillarCenter, shot.originPos, hitDir, 0.0F, 0.38F, 0,
                               unstable ? td::CombatVisualEvent::kCritical : std::uint8_t{0}});
        if (unstable) {
            SetTerrainNotice("Pillar unstable | The next hit knocks it down");
        }
        return;
    }
    const int dx = cell.x - shot.source.cell.x;
    const int dz = cell.z - shot.source.cell.z;
    const auto forward = ForwardStep(shot.source.facing);
    const bool alongX = std::abs(dx) > std::abs(dz) ||
                        (std::abs(dx) == std::abs(dz) && forward.x != 0);
    pillar->fallStep = alongX ? TileCoord{dx > 0 ? 1 : -1, 0} : TileCoord{0, dz > 0 ? 1 : -1};
    PushCombatVisualEvent({td::CombatVfxKind::ObstacleHit, shot.damageOwnerId, td::kInvalidEntity,
                           pillarCenter, shot.originPos,
                           {static_cast<float>(pillar->fallStep->x), 0.0F, static_cast<float>(pillar->fallStep->z)},
                           0.0F, 0.44F, 0, td::CombatVisualEvent::kCritical | td::CombatVisualEvent::kVariant});
}

void Game::UpdatePillars(float deltaSeconds) {
    for (auto& pillar : m_pillars) {
        if (pillar.fallStep && !pillar.collapsed) {
            pillar.fallElapsed += deltaSeconds;
            if (pillar.fallElapsed >= kPillarFallSeconds) {
                FinishCollapse(pillar);
                if (m_grid.Contains(pillar.cell)) m_obstacleDestroyed[CellIndex(pillar.cell)] = 1;
            }
        }
    }
}

void Game::FinishCollapse(Pillar& pillar) {
    pillar.collapsed = true;
    const TileCoord near = PillarSweepCell(pillar, 1);
    const TileCoord landing = PillarSweepCell(pillar, 2);
    const glm::vec3 fallDir = pillar.fallStep
        ? glm::vec3{static_cast<float>(pillar.fallStep->x), 0.0F, static_cast<float>(pillar.fallStep->z)}
        : glm::vec3{0.0F, 0.0F, 1.0F};
    PushCombatVisualEvent({td::CombatVfxKind::ObstacleBreak, td::kInvalidEntity, td::kInvalidEntity,
                           m_grid.CellCenter(pillar.cell),
                           m_grid.Contains(landing) ? m_grid.CellCenter(landing) : m_grid.CellCenter(pillar.cell),
                           fallDir, 0.0F, 0.78F, 0, td::CombatVisualEvent::kCritical});
    // Freeze membership before carrier unloading can move a passenger.
    m_crushed.clear();
    for (std::size_t i = 0; i < m_enemies.size(); ++i) {
        const Enemy& enemy = m_enemies[i];
        if (enemy.inStasis || enemy.isFlying || enemy.IsAirdropping()) continue;
        const auto cell = m_grid.WorldToCell(enemy.position);
        if (cell == near || cell == landing) CheckedPush(m_crushed, i);
    }
    const bool crushed = !m_crushed.empty();
    for (const auto i : m_crushed) {
        RecordDeath(m_enemies[i]);
        PushCombatVisualEvent({td::CombatVfxKind::EnemyDeath, static_cast<td::EntityId>(m_enemies[i].id),
                               td::kInvalidEntity, EnemyDisplayPosition(m_enemies[i]), m_enemies[i].position,
                               m_enemies[i].colorTint, 0.0F, 0.55F, 3, 0});
        QueueDeathBurst(m_enemies[i]);
    }
    m_kills += static_cast<int>(m_crushed.size());
    std::size_t removed = 0;
    for (std::size_t i = 0; i < m_enemies.size(); ++i) {
        if (removed < m_crushed.size() && m_crushed[removed] == i) ++removed;
        else if (removed) m_enemies[i - removed] = std::move(m_enemies[i]);
    }
    m_enemies.erase(m_enemies.end() - static_cast<std::ptrdiff_t>(removed), m_enemies.end());

    if (m_grid.Contains(landing)) {
        const auto kind = m_grid.At(landing).kind;
        const bool supportsRock = kind == TileKind::Path || kind == TileKind::Build ||
                                  kind == TileKind::Ground;
        if (supportsRock && !StructuresAt(landing).Any()) {
            m_candidateRoutes.Rebuild(m_grid, Goals().data(), Goals().size(), m_boxes, &m_rocks, landing, m_stoneIndex.data());
            if (RoutesAreSafe(m_candidateRoutes, landing)) {
                CheckedPush(m_rocks, landing);
                RefreshRouteFields();
                SetTerrainNotice(crushed ? "Pillar crushed enemies | Rock blocks the route"
                                         : "Pillar collapsed | Rock blocks the route");
                return;
            }
        }
    }
    SetTerrainNotice("Pillar collapsed | Debris did not block the route");
}

void Game::SetTerrainNotice(const char* notice) {
    m_terrainNotice = notice;
    m_terrainNoticeTime = 4.0F;
}
