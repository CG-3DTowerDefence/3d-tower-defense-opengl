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

int PeriodicTicks(float& progress, float seconds, float period, int limit) {
    progress += seconds;
    const float ticks = std::floor(progress / period);
    progress = std::fmod(progress, period);
    return static_cast<int>(std::min(ticks, static_cast<float>(limit)));
}

} // namespace

TileEffect Game::EnemyFloor(const Enemy& enemy) const {
    if (enemy.isFlying || enemy.IsAirdropping()) {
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
    if (enemy.isFlying || enemy.IsAirdropping() || effect != TileEffect::Originium) {
        enemy.originiumTickRemaining = kEnemyOriginiumFirstTick;
        return;
    }
    enemy.originiumTickRemaining -= seconds;
    if (enemy.originiumTickRemaining <= 0.0F) {
        float elapsedAfterFirstTick = -enemy.originiumTickRemaining;
        --enemy.health;
        enemy.health -= PeriodicTicks(elapsedAfterFirstTick, 0.0F, kOriginiumTickSeconds, enemy.health);
        enemy.originiumTickRemaining = kOriginiumTickSeconds - elapsedAfterFirstTick;
    }
}

void Game::AdvanceTowerFloor(Tower& tower, float seconds) {
    switch (TowerFloor(tower)) {
        case TileEffect::Originium:
            tower.health -= PeriodicTicks(tower.tileTick, seconds, kOriginiumTickSeconds, tower.health - 1);
            break;
        case TileEffect::Heal:
            tower.health += PeriodicTicks(tower.tileTick, seconds, 1.0F, kTowerHealth - tower.health);
            break;
        default:
            tower.tileTick = 0.0F;
            break;
    }
}

void Game::AdvanceHealingInStorm(Tower& tower, float seconds) {
    const bool healFirst = tower.tileTick >= tower.effects.stormTickProgress;
    const double healTime = static_cast<double>(tower.tileTick) + seconds;
    const double stormTime = tower.effects.stormTickProgress + seconds;
    const double heals = std::floor(healTime);
    const double hits = std::floor(stormTime);
    tower.tileTick = static_cast<float>(healTime - heals);
    tower.effects.stormTickProgress = stormTime - hits;
    const auto heal = [&] { tower.health = std::min(kTowerHealth, tower.health + 1); };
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
    return {FindTower(cell) || HasBox(cell) || HasRock(cell) || FindPillar(cell), HasPad(cell)};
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
        m_pads.push_back(cell);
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

RouteField Game::BuildRoutesTo(const std::vector<TileCoord>& targets,
                               const std::vector<TileCoord>& boxes,
                               const std::vector<TileCoord>& rocks,
                               std::optional<TileCoord> candidate) const {
    auto blockers = boxes;
    blockers.insert(blockers.end(), rocks.begin(), rocks.end());
    return RouteField(m_grid, targets, blockers, candidate, m_levelConfig.portals);
}

RouteField Game::BuildRoutes(const std::vector<TileCoord>& boxes, const std::vector<TileCoord>& rocks,
                             std::optional<TileCoord> candidate) const {
    return BuildRoutesTo(m_levelConfig.EffectiveGoals(), boxes, rocks, candidate);
}

bool Game::RoutesAreSafe(const RouteField& routes, std::optional<TileCoord> blocked) const {
    const auto spawns = m_levelConfig.EffectiveGroundSpawns();
    for (const auto spawn : spawns) {
        if (!routes.ReachesGoal(spawn)) {
            return false;
        }
    }
    return std::all_of(m_enemies.begin(), m_enemies.end(), [&](const Enemy& enemy) {
        if (enemy.isFlying || enemy.IsAirdropping()) {
            return true;
        }
        const auto cell = m_grid.WorldToCell(enemy.position);
        return cell && CanRejoinRoute(*cell, routes, blocked) &&
               (!enemy.forced || enemy.forced->intoPit ||
                CanRejoinRoute(enemy.forced->destination, routes, blocked));
    });
}

bool Game::RemoveRock(TileCoord cell) {
    if (m_phase == Phase::Victory || m_phase == Phase::Defeat || !HasRock(cell)) {
        return false;
    }
    auto rocks = m_rocks;
    rocks.erase(std::find(rocks.begin(), rocks.end(), cell));
    auto routes = BuildRoutes(m_boxes, rocks);
    m_rocks = std::move(rocks);
    ApplyRoutes(std::move(routes));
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
    if (pillar->health > 0) {
        pillar->health = std::max(0, pillar->health - shot.damage);
        if (pillar->health == 0) {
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
}

void Game::UpdatePillars(float deltaSeconds) {
    for (auto& pillar : m_pillars) {
        if (pillar.fallStep && !pillar.collapsed) {
            pillar.fallElapsed += deltaSeconds;
            if (pillar.fallElapsed >= kPillarFallSeconds) {
                FinishCollapse(pillar);
            }
        }
    }
}

void Game::FinishCollapse(Pillar& pillar) {
    pillar.collapsed = true;
    const TileCoord near = PillarSweepCell(pillar, 1);
    const TileCoord landing = PillarSweepCell(pillar, 2);
    const auto dead = std::remove_if(m_enemies.begin(), m_enemies.end(), [&](const Enemy& enemy) {
        if (enemy.isFlying || enemy.IsAirdropping()) {
            return false;
        }
        const auto cell = m_grid.WorldToCell(enemy.position);
        return cell == near || cell == landing;
    });
    const bool crushed = dead != m_enemies.end();
    for (auto it = dead; it != m_enemies.end(); ++it) {
        QueueDeathBurst(*it);
    }
    m_kills += static_cast<int>(m_enemies.end() - dead);
    m_enemies.erase(dead, m_enemies.end());

    if (m_grid.Contains(landing)) {
        const auto kind = m_grid.At(landing).kind;
        const bool supportsRock = kind == TileKind::Path || kind == TileKind::Build ||
                                  kind == TileKind::Ground;
        if (supportsRock && !StructuresAt(landing).Any()) {
            auto routes = BuildRoutes(m_boxes, m_rocks, landing);
            if (RoutesAreSafe(routes, landing)) {
                m_rocks.push_back(landing);
                ApplyRoutes(std::move(routes));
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
