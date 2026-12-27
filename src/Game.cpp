#include "Game.h"
#include "LevelMap.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <type_traits>
#include <utility>

namespace {

constexpr float kFloodedSpeed = 0.50F;
constexpr float kSubmergedFireRate = 0.50F;
constexpr float kFrozenEnemySpeed = 0.60F;
constexpr float kDarkSpeed = 1.45F;
constexpr float kHasteEnemySpeed = 1.40F;
constexpr float kHasteShotInterval = 0.65F;
constexpr double kStormTickSeconds = 1.0;
constexpr int kStormMinHealth = 1;
constexpr float kShotInterval = 0.72F;
constexpr float kProjectileSpeed = 10.0F;
constexpr float kSlowSeconds = 1.5F;
constexpr float kSlowSpeed = 0.62F;
constexpr float kSplashRadius = 0.90F;
constexpr float kPi = 3.14159265358979323846F;
constexpr float kLambBurstRadius = 0.20F;

} // namespace

Game::Game(int initialCost, LevelId level)
    : Game({GetLevelConfig(level), CreateLevelMap(level)}, true, initialCost, initialCost != kInitialCost) {}

Game::Game(LevelData level, bool legacy, int cost, bool overrideCost)
    : m_levelConfig(std::move(level.config)),
      m_grid(std::move(level.grid)),
      m_environment(m_grid, m_levelConfig.entryCell),
      m_candidateRoutes(m_grid, Goals(), m_boxes, std::nullopt, m_levelConfig.portals),
      m_targetRoutes(m_grid, Goals(), m_boxes, std::nullopt, m_levelConfig.portals),
      m_routes(m_grid, Goals(), m_boxes, std::nullopt, m_levelConfig.portals),
      m_breachRoutes(m_grid, Goals(), m_boxes, std::nullopt, m_levelConfig.portals),
      m_usesLegacyWavePlan(legacy),
      m_initialCost(std::clamp(cost, 0, kMaxCost)),
      m_ctorCostOverride(overrideCost),
      m_cost(m_initialCost) {
    if (m_levelConfig.originalSpawnEvents || !m_levelConfig.spawnEvents.empty())
        m_levelConfig.NormalizeTimeline();
    m_levelConfig.SyncPillarYaws();
    if (m_levelConfig.enemyTemplates.empty()) m_defaults = DefaultEnemyTemplates();
    PrepareCombatStorage();
    RebuildCustomSchedule();
    Reset();
    for (const auto& wave : m_effectiveWaves)
        for (const auto& g : wave.groups)
            if (g.spawnType == SpawnSourceType::Airdrop && !Goals().empty() &&
                !LandingCell(g.dropCell, m_routes, std::nullopt))
                throw std::invalid_argument("no reachable airdrop landing");
    if (!CarrierRoutesSafe(std::nullopt))
        throw std::invalid_argument("invalid or unreachable carrier unloadCell");
}

std::string_view Game::EnemyName(const Enemy& enemy) const {
    if (enemy.templateIndex < 0) return {};
    return Templates().at(static_cast<std::size_t>(enemy.templateIndex)).name;
}

const std::vector<PathWaypoint>& Game::EnemyWaypoints(const Enemy& enemy) const {
    if (enemy.groupIndex < 0) return m_emptyPath;
    return m_effectiveWaves.at(static_cast<std::size_t>(enemy.waveIndex))
        .groups.at(static_cast<std::size_t>(enemy.groupIndex)).waypoints;
}

bool Game::IsGoalCell(TileCoord cell) const {
    const auto& goals = Goals();
    return std::find(goals.begin(), goals.end(), cell) != goals.end();
}

float Game::FlyingCruiseHeight(float worldX, float worldZ, float lift) const {
    const glm::vec3 gridMin = m_grid.Min();
    const float tile = m_grid.TileSize();
    const int cx = std::clamp(static_cast<int>(std::floor((worldX - gridMin.x) / tile)), 0, m_grid.CellsX() - 1);
    const int cz = std::clamp(static_cast<int>(std::floor((worldZ - gridMin.z) / tile)), 0, m_grid.CellsZ() - 1);
    float maxH = 0.0F;
    for (int dz = -1; dz <= 1; ++dz) {
        for (int dx = -1; dx <= 1; ++dx) {
            const TileCoord neighbor{cx + dx, cz + dz};
            if (m_grid.Contains(neighbor)) {
                maxH = std::max(maxH, m_grid.At(neighbor).height);
            }
        }
    }
    return maxH + lift;
}

float Game::EnemyCruiseHeight(const Enemy& enemy, float worldX, float worldZ) const {
    // An authored flightHeight is an absolute cruise altitude (B5), not a lift above
    // whatever terrain happens to be under the enemy.
    if (enemy.flightHeight > 0.0F) {
        return enemy.flightHeight;
    }
    return FlyingCruiseHeight(worldX, worldZ);
}

void Game::RebuildCustomSchedule() {
    m_waveRuntimes.clear();
    m_waveClock = 0.0;
    m_startedWaves = 0;
    m_nextWave = 0;
    m_defaultSpawnRoundRobin = 0;
    m_waveRuntimes.resize(m_effectiveWaves.size());
    for (std::size_t wi = 0; wi < m_effectiveWaves.size(); ++wi) {
        auto& runtime = m_waveRuntimes[wi];
        runtime.schedule.reserve(static_cast<std::size_t>(m_effectiveWaves[wi].EnemyCount()));
        const auto& groups = m_effectiveWaves[wi].groups;
        for (std::size_t gi = 0; gi < groups.size(); ++gi) {
            const auto& group = groups[gi];
            const int count = std::max(1, group.count);
            const float interval = std::max(0.05F, group.intervalSeconds);
            const float startTime = std::max(0.0F, group.offsetSeconds);
            for (int i = 0; i < count; ++i) {
                CheckedPush(runtime.schedule, ScheduledSpawn{
                    startTime + interval * static_cast<float>(i),
                    group.spawnType,
                    group.spawnIndex,
                    group.dropCell,
                    group.enemyTemplateId,
                    group.pathMode,
                    group.targetGoalIndex,
                    static_cast<int>(gi),
                    group.isKeyTarget,
                    group.moveActivationTime,
                    group.attackActivationTime,
                    group.abilityActivationTime,
                    group.unloadCell});
            }
            if (group.isKeyTarget) {
                runtime.keyTotal += count;
            }
        }
        runtime.total = static_cast<int>(runtime.schedule.size());
        // Stable sort keeps authored group order for identical timestamps, which
        // exactly reproduces the legacy flat spawnEvents schedule.
        std::stable_sort(runtime.schedule.begin(), runtime.schedule.end(),
            [](const ScheduledSpawn& a, const ScheduledSpawn& b) { return a.time < b.time; });
    }
}

void Game::SpawnDueStructuredWaves() {
    for (std::size_t wi = 0; wi < m_waveRuntimes.size(); ++wi) {
        auto& runtime = m_waveRuntimes[wi];
        if (!runtime.started) continue;
        const double elapsed = m_waveClock - runtime.startedAt;
        while (runtime.cursor < runtime.schedule.size() &&
               static_cast<double>(runtime.schedule[runtime.cursor].time) <= elapsed) {
            const ScheduledSpawn& item = runtime.schedule[runtime.cursor++];
            if (item.isKeyTarget) ++runtime.keySpawned;
            SpawnScheduledEnemy(item, static_cast<int>(wi));
        }
    }
}

namespace {
bool CanFireDeathrattle(const Game::Enemy& e) {
    return !e.deathrattleFired && !e.silenced && e.lastDeathCause != Game::DamageCause::VoidKill;
}
bool CanSpawnOnDeath(const Game::Enemy& e) {
    return CanFireDeathrattle(e) && (e.deathrattle == DeathrattleKind::Split ||
        (e.customMaxHp == 0 && e.archetype == EnemyArchetype::Armored));
}
} // namespace

void Game::RefreshWaveLiveCounts() {
    for (auto& runtime : m_waveRuntimes) {
        runtime.live = 0;
        runtime.keyAlive = 0;
    }
    for (const auto& enemy : m_enemies) {
        if (enemy.waveIndex < 0 || enemy.waveIndex >= static_cast<int>(m_waveRuntimes.size())) {
            continue;
        }
        auto& runtime = m_waveRuntimes[static_cast<std::size_t>(enemy.waveIndex)];
        if (enemy.health <= 0) {
            // A direct tower hit can precede the next death sweep. Reserve the
            // wave, but do not count the dead parent as a live key target.
            if (CanSpawnOnDeath(enemy)) ++runtime.live;
            continue;
        }
        ++runtime.live;
        if (enemy.isKeyTarget) ++runtime.keyAlive;
    }
    const auto reserveWave = [&](int index) {
        if (index >= 0 && static_cast<std::size_t>(index) < m_waveRuntimes.size())
            ++m_waveRuntimes[static_cast<std::size_t>(index)].live;
    };
    for (const auto& split : m_pendingSplits) reserveWave(split.waveIndex);
    for (const auto& burst : m_pendingBursts) reserveWave(burst.waveIndex);
    for (auto& runtime : m_waveRuntimes) {
        if (!runtime.started) continue;
        const bool cleared = runtime.cursor >= runtime.schedule.size() && runtime.live == 0;
        if (cleared) {
            if (runtime.clearedAt < 0.0) runtime.clearedAt = m_waveClock;
        } else {
            runtime.clearedAt = -1.0;
        }
    }
}

void Game::StartStructuredWave(std::size_t index) {
    if (index >= m_waveRuntimes.size()) return;
    auto& runtime = m_waveRuntimes[index];
    if (runtime.started) return;
    runtime.started = true;
    runtime.startedAt = m_waveClock;
    runtime.clearedAt = -1.0;
    runtime.conditionAt = -1.0;
    m_startedWaves = std::max(m_startedWaves, index + 1);
    m_nextWave = std::max(m_nextWave, index + 1);
}

bool Game::PreviousWaveSatisfiesTrigger(std::size_t waveIndex, WaveTriggerType type) const {
    if (waveIndex == 0) {
        // The first wave has no predecessor: time-based start and "cleared"
        // conditions are immediately eligible; key-target waits fall back to
        // "previous wave cleared" so a mis-authored level cannot soft-lock.
        return true;
    }
    const auto& previous = m_waveRuntimes[waveIndex - 1];
    if (!previous.started) return false;
    const bool spawnsDone = previous.cursor >= previous.schedule.size();
    switch (type) {
        case WaveTriggerType::PreviousWaveCleared:
            return spawnsDone && previous.live == 0;
        case WaveTriggerType::TargetDefeated:
            if (previous.keyTotal == 0) {
                return spawnsDone && previous.live == 0;
            }
            return previous.keySpawned >= previous.keyTotal && previous.keyAlive == 0;
        case WaveTriggerType::RemainingAtMost: {
            int living = 0;
            for (const auto& enemy : m_enemies) {
                if (enemy.health > 0) ++living;
            }
            return living <= m_effectiveWaves[waveIndex].trigger.remainingThreshold;
        }
        case WaveTriggerType::ObstacleDestroyed: {
            const auto cell = m_effectiveWaves[waveIndex].trigger.obstacleCell;
            return m_grid.Contains(cell) && m_obstacleDestroyed[CellIndex(cell)] != 0;
        }
        case WaveTriggerType::AfterTime:
        case WaveTriggerType::Count:
        default:
            return true; // Time-only; delay is measured from the previous wave start.
    }
}

void Game::UpdateStructuredWaves(float deltaSeconds) {
    m_waveClock += static_cast<double>(deltaSeconds);
    RefreshWaveLiveCounts();
    SpawnDueStructuredWaves();
    RefreshWaveLiveCounts();
    while (m_nextWave < m_waveRuntimes.size()) {
        const std::size_t index = m_nextWave;
        const WaveTrigger& trigger = m_effectiveWaves[index].trigger;
        const double armedAt = index == 0 ? 0.0 : m_waveRuntimes[index - 1].startedAt;
        const double elapsed = m_waveClock - armedAt;
        bool fire = false;
        if (trigger.type == WaveTriggerType::AfterTime || trigger.type == WaveTriggerType::Count) {
            fire = elapsed >= static_cast<double>(trigger.delaySeconds);
        } else {
            const bool condition = PreviousWaveSatisfiesTrigger(index, trigger.type);
            auto& runtime = m_waveRuntimes[index];
            if (condition) {
                if (runtime.conditionAt < 0.0) runtime.conditionAt = m_waveClock;
                fire = m_waveClock >= runtime.conditionAt + static_cast<double>(trigger.delaySeconds);
            } else {
                runtime.conditionAt = -1.0;
            }
            if (!fire && trigger.maxWaitSeconds > 0.0F &&
                elapsed >= static_cast<double>(trigger.maxWaitSeconds)) {
                fire = true;
            }
        }
        if (!fire) break;
        StartStructuredWave(index);
        SpawnDueStructuredWaves();
        RefreshWaveLiveCounts();
    }
}

int Game::PendingSpawns() const {
    if (UsesLegacyWavePlan()) {
        return m_wave.Pending();
    }
    int pending = 0;
    for (const auto& runtime : m_waveRuntimes) {
        pending += static_cast<int>(runtime.schedule.size() - runtime.cursor);
    }
    return pending;
}

bool Game::WaveStarted(int index) const {
    return index >= 0 && index < static_cast<int>(m_waveRuntimes.size()) &&
           m_waveRuntimes[static_cast<std::size_t>(index)].started;
}

int Game::WaveSpawnedCount(int index) const {
    if (index < 0 || index >= static_cast<int>(m_waveRuntimes.size())) return 0;
    return static_cast<int>(m_waveRuntimes[static_cast<std::size_t>(index)].cursor);
}

int Game::WaveTotalCount(int index) const {
    if (index < 0 || index >= static_cast<int>(m_waveRuntimes.size())) return 0;
    return m_waveRuntimes[static_cast<std::size_t>(index)].total;
}

int Game::WaveLiveCount(int index) const {
    int living = 0;
    for (const auto& enemy : m_enemies) {
        if (enemy.health > 0 && enemy.waveIndex == index) ++living;
    }
    return living;
}

int Game::WaveKeyAlive(int index) const {
    int living = 0;
    for (const auto& enemy : m_enemies) {
        if (enemy.health > 0 && enemy.isKeyTarget && enemy.waveIndex == index) ++living;
    }
    return living;
}

std::optional<TileCoord> Game::ResolveFlyingGoalCell(const Enemy& enemy, TileCoord fromCell) const {
    if (enemy.carrierCapacity && !enemy.unloaded && enemy.unloadCell != kInvalidCell &&
        fromCell != enemy.unloadCell) return enemy.unloadCell;
    const auto& goals = Goals();
    if (goals.empty()) {
        return std::nullopt;
    }
    if (enemy.targetGoalIndex >= 0 && enemy.targetGoalIndex < static_cast<int>(goals.size())) {
        const TileCoord chosen = goals[static_cast<std::size_t>(enemy.targetGoalIndex)];
        return chosen == fromCell ? std::nullopt : std::optional<TileCoord>(chosen);
    }
    if (IsGoalCell(fromCell)) {
        return std::nullopt;
    }
    const glm::vec3 fromPos = m_grid.CellCenter(fromCell);
    TileCoord best = goals.front();
    float bestDistSq = std::numeric_limits<float>::infinity();
    for (const auto goal : goals) {
        const glm::vec3 p = m_grid.CellCenter(goal);
        const float dx = p.x - fromPos.x;
        const float dz = p.z - fromPos.z;
        const float d2 = dx * dx + dz * dz;
        if (d2 < bestDistSq) {
            bestDistSq = d2;
            best = goal;
        }
    }
    return best;
}

std::optional<TileCoord> Game::NextEnemyStep(Enemy& enemy, TileCoord fromCell, bool allowWaitStart) {
    return QueryStep(enemy, fromCell, enemy.nextWaypointIndex,
                     allowWaitStart ? &enemy.waypointWaitRemaining : nullptr);
}

std::optional<TileCoord> Game::QueryStep(const Enemy& enemy, TileCoord fromCell,
                                        std::size_t& cursor, float* wait) const {
    // Arrival at an entrance is a discrete action, never a walk to the exit.
    if (FindPortalEntry(fromCell)) return fromCell;
    if (enemy.pathMode == SpawnPathMode::Waypoints) {
        while (cursor < EnemyWaypoints(enemy).size()) {
            const auto& wp = EnemyWaypoints(enemy)[cursor];
            if (fromCell == wp.cell) {
                if (wait && wp.waitSeconds > 0.0F) {
                    *wait = wp.waitSeconds;
                }
                ++cursor;
                continue;
            }
            m_targetRoutes.Rebuild(m_grid, &wp.cell, 1, m_boxes, &m_rocks, std::nullopt,
                m_stoneIndex.data(), enemy.canBreachObstacles ? RoutePolicy::Breacher : RoutePolicy::Normal);
            if (const auto next = NextEnemyCell(fromCell, m_targetRoutes)) {
                return next;
            }
            // Waypoint unreachable (e.g., blocked by a box or placed off-route) -> skip and fall back.
            ++cursor;
        }
    }

    // Explicit unloading is the final waypoint before the selected goal.
    if (enemy.carrierCapacity && !enemy.unloaded && enemy.unloadCell != kInvalidCell &&
        fromCell != enemy.unloadCell) {
        m_targetRoutes.Rebuild(m_grid, &enemy.unloadCell, 1, m_boxes, &m_rocks, std::nullopt,
            m_stoneIndex.data(), enemy.canBreachObstacles ? RoutePolicy::Breacher : RoutePolicy::Normal);
        return NextEnemyCell(fromCell, m_targetRoutes);
    }
    const auto& goals = Goals();
    if (enemy.targetGoalIndex >= 0 && enemy.targetGoalIndex < static_cast<int>(goals.size())) {
        const TileCoord targetGoal = goals[static_cast<std::size_t>(enemy.targetGoalIndex)];
        if (fromCell == targetGoal) {
            return std::nullopt;
        }
        m_targetRoutes.Rebuild(m_grid, &targetGoal, 1, m_boxes, &m_rocks, std::nullopt,
            m_stoneIndex.data(), enemy.canBreachObstacles ? RoutePolicy::Breacher : RoutePolicy::Normal);
        if (const auto next = NextEnemyCell(fromCell, m_targetRoutes)) {
            return next;
        }
    }
    if (IsGoalCell(fromCell)) {
        return std::nullopt;
    }
    // Hammers can plan through boxes and breachable stones, never pillars or debris.
    return NextEnemyCell(fromCell, enemy.canBreachObstacles ? m_breachRoutes : m_routes);
}

bool Game::CarrierRoutesSafe(std::optional<TileCoord> blocked) const {
    for (const auto& wave : m_effectiveWaves) {
        for (const auto& group : wave.groups) {
            const TileCoord unload = group.unloadCell;
            if (unload == kInvalidCell) continue;
            const auto index = std::clamp(group.enemyTemplateId, 0, static_cast<int>(Templates().size()) - 1);
            const auto& tpl = Templates()[static_cast<std::size_t>(index)];
            if (!tpl.carrierCapacity) continue;
            if (!m_grid.Contains(unload) || blocked == unload || !IsGroundWalkable(m_grid.At(unload).kind) ||
                HasBreachableRock(unload) || HasBox(unload) || HasRock(unload) || FindPillar(unload)) return false;
            const bool air = tpl.isFlying || group.spawnType == SpawnSourceType::Air ||
                (GroundSpawns().empty() && group.spawnType != SpawnSourceType::Airdrop);
            const auto policy = tpl.canBreachObstacles ? RoutePolicy::Breacher : RoutePolicy::Normal;
            const auto buildTo = [&](const TileCoord* cells, std::size_t count, RoutePolicy mode) {
                m_targetRoutes.Rebuild(m_grid, cells, count, m_boxes, &m_rocks, blocked,
                                       m_stoneIndex.data(), mode);
            };
            // Passengers must be able to leave the drop site on ordinary ground.
            buildTo(Goals().data(), Goals().size(), RoutePolicy::Normal);
            if (!m_targetRoutes.ReachesGoal(unload)) return false;
            if (air) continue;
            TileCoord start = group.dropCell;
            if (group.spawnType != SpawnSourceType::Airdrop) {
                if (GroundSpawns().empty()) return false;
                const auto i = std::clamp(group.spawnIndex, 0, static_cast<int>(GroundSpawns().size()) - 1);
                start = GroundSpawns()[static_cast<std::size_t>(i)];
            }
            if (group.spawnType == SpawnSourceType::Airdrop) {
                const auto landing = LandingCell(start, m_targetRoutes, blocked);
                if (!landing) return false;
                start = *landing;
            }
            if (group.pathMode == SpawnPathMode::Waypoints) {
                for (const auto& wp : group.waypoints) {
                    buildTo(&wp.cell, 1, policy);
                    if (!m_targetRoutes.ReachesGoal(start)) return false;
                    const auto* portal = FindPortalEntry(wp.cell);
                    start = portal && wp.cell != unload ? portal->exitCell : wp.cell;
                }
            }
            buildTo(&unload, 1, policy);
            if (!m_targetRoutes.ReachesGoal(start)) return false;
            for (const auto& carrier : m_enemies) {
                if (carrier.unloadCell != unload || carrier.unloaded || !carrier.carrierCapacity ||
                    carrier.isFlying || carrier.canBreachObstacles != tpl.canBreachObstacles) continue;
                const auto cell = m_grid.WorldToCell(carrier.position);
                if (cell && !CanRejoinRoute(*cell, m_targetRoutes, blocked)) return false;
            }
            if (group.targetGoalIndex >= 0 && group.targetGoalIndex < static_cast<int>(Goals().size())) {
                buildTo(&Goals()[static_cast<std::size_t>(group.targetGoalIndex)], 1, policy);
                const auto* portal = FindPortalEntry(unload);
                if (!m_targetRoutes.ReachesGoal(portal ? portal->exitCell : unload)) return false;
            }
        }
    }
    return true;
}

bool Game::IsPortalCell(TileCoord cell) const {
    return std::any_of(m_levelConfig.portals.begin(), m_levelConfig.portals.end(), [cell](const PortalPair& p) {
        return p.entryCell == cell || p.exitCell == cell;
    });
}

const PortalPair* Game::FindPortalEntry(TileCoord cell) const {
    for (const auto& p : m_levelConfig.portals) {
        if (p.entryCell == cell) {
            return &p;
        }
    }
    return nullptr;
}

void Game::SetLevel(LevelId id) {
    LoadLevel({GetLevelConfig(id), CreateLevelMap(id)}, true);
}

void Game::SetLevel(LevelData level) {
    LoadLevel(std::move(level), false);
}

void Game::SetPlayableLevel(LevelData level) {
    ApplyBattleSettings(level.config);
    LoadLevel(std::move(level), false, m_ruleset == TowerRuleset::Classes8
        ? td::OperatorProfile::Battle : td::OperatorProfile::Original);
}

void Game::LoadLevel(LevelData level, bool useLegacyWavePlan, td::OperatorProfile profile) {
    const int cost = m_ctorCostOverride ? m_initialCost : level.config.initialCost;
    Game next(std::move(level), useLegacyWavePlan, cost, m_ctorCostOverride);
    next.m_ruleset = m_ruleset;
    next.m_operatorProfile = profile;
    next.m_generation = m_generation;
    const auto& spawns = next.GroundSpawns();
    TileCoord lightSeed = kInvalidCell;
    if (!spawns.empty() && next.m_grid.Contains(spawns.front())) lightSeed = spawns.front();
    else if (!next.m_levelConfig.airSpawns.empty() && next.m_grid.Contains(next.m_levelConfig.airSpawns.front())) {
        lightSeed = next.m_levelConfig.airSpawns.front();
    }
    next.m_environment.Reconfigure(next.m_grid, lightSeed);
    next.Reset();
    static_assert(std::is_nothrow_move_assignable_v<Game>, "level commit must be atomic");
    *this = std::move(next);
}

bool Game::TrySetLevel(const LevelData& level, std::string* errorOut) {
    try {
        SetLevel(level);
        if (errorOut) errorOut->clear();
        return true;
    } catch (const std::exception& e) {
        if (errorOut) *errorOut = e.what();
        return false;
    }
}

const Game::Tower* Game::FindTower(TileCoord cell) const {
    const auto found = std::find_if(m_towers.begin(), m_towers.end(),
        [cell](const Tower& tower) { return tower.placement.cell == cell; });
    return found == m_towers.end() ? nullptr : &*found;
}

Game::Placement Game::CardAvailability(TowerPreset preset) const {
    if (m_phase == Phase::Victory || m_phase == Phase::Defeat) {
        return Placement::GameOver;
    }
    if (RedeployRemaining(preset) > 0.0F) {
        return Placement::Redeploying;
    }
    return m_cost >= StatsOf(preset).cost ? Placement::Allowed : Placement::InsufficientCost;
}

Game::Placement Game::CheckPlacement(TileCoord cell, TowerPreset preset) const {
    if (m_phase == Phase::Victory || m_phase == Phase::Defeat) {
        return Placement::GameOver;
    }
    if (!m_grid.Contains(cell)) {
        return Placement::OutsideMap;
    }
    const Tile& tile = m_grid.At(cell);
    const auto structures = StructuresAt(cell);
    if (structures.blocksTower) {
        return Placement::Occupied;
    }
    if (structures.pad) {
        return CardAvailability(preset);
    }
    if (IsPortalCell(cell)) {
        return Placement::Blocked;
    }
    // Flat legacy "build" tiles still accept ground operators.
    const bool build = IsHighGroundDeployable(tile.kind);
    const bool ground = IsGroundDeployable(tile.kind) || (build && tile.height <= 0.0F);
    const bool high = build && tile.height > 0.0F;
    if (!ground && !high) {
        return Placement::Blocked;
    }
    if (preset == TowerPreset::Fan ? !high : !ground) {
        return Placement::WrongHeight;
    }
    return m_environment.IsDark(cell) ? Placement::Dark : CardAvailability(preset);
}

Game::Placement Game::PlaceTower(const TowerPlacement& placement) {
    const Placement result = CheckPlacement(placement.cell, placement.preset);
    if (result == Placement::Allowed) {
        const auto instance = NewTowerId(placement.cell);
        CheckedPush(m_towers, {placement});
        m_towers.back().combat.id = instance;
        auto& tower = m_towers.back();
        tower.onPad = HasPad(placement.cell);
        tower.deployOrder = ++m_nextDeployOrder;
        tower.paidCost = StatsOf(placement.preset).cost;
        m_cost -= StatsOf(placement.preset).cost;
        if (m_environment.State() == EnvironmentState::Freeze) {
            tower.effects.frozenRemaining = kDeploymentFreezeSeconds;
        }
        m_environment.AddTowerLight(placement);
        if (m_phase == Phase::Wave) {
            for (auto& enemy : m_enemies) {
                if (m_grid.WorldToCell(enemy.position) == placement.cell) {
                    TryAssignBlock(enemy, tower);
                }
            }
        }
    }
    return result;
}

bool Game::RetreatTower(TileCoord cell) {
    if (m_phase == Phase::Victory || m_phase == Phase::Defeat) {
        return false;
    }
    const auto* tower = FindTower(cell);
    if (!tower) {
        return false;
    }
    const auto preset = tower->placement.preset;
    const bool m1 = tower->m1Combat;
    const auto cls = tower->cls;
    // M1 towers refund half of what they actually cost; legacy towers keep the
    // preset-based refund (paidCost == StatsOf(preset).cost).
    const int refund = tower->paidCost > 0 ? tower->paidCost / 2 : RetreatRefund(preset);
    RemoveTowerAt(cell);
    m_cost = std::min(kMaxCost, m_cost + refund);
    if (m_cost == kMaxCost) {
        m_costProgress = 0.0;
    }
    if (!m1) {
        m_redeploy[PresetIndex(preset)] = kRedeploySeconds;
    } else {
        // M2: 8 职业独立再部署槽，重进冷却时清零本轮已减秒数
        const std::size_t classIndex = static_cast<std::size_t>(cls);
        m_redeployM1[classIndex] = 10.0F;
        m_redeployReducedM1[classIndex] = 0.0F;
    }
    return true;
}

bool Game::RemoveTowerAt(TileCoord cell) {
    const auto tower = std::find_if(m_towers.begin(), m_towers.end(),
        [cell](const Tower& candidate) { return candidate.placement.cell == cell; });
    if (tower == m_towers.end()) {
        return false;
    }
    ReleaseBlocks(cell);
    m_towers.erase(tower);
    m_resonance.Restart(m_grid, cell);
    m_environment.ResetLights();
    for (const Tower& remaining : m_towers) {
        m_environment.AddTowerLight(remaining.placement);
    }
    return true;
}

bool Game::HasBox(TileCoord cell) const {
    return std::find(m_boxes.begin(), m_boxes.end(), cell) != m_boxes.end();
}

Game::Placement Game::BoxAvailability() const {
    if (m_phase == Phase::Victory || m_phase == Phase::Defeat) {
        return Placement::GameOver;
    }
    return AvailableBoxes() > 0 ? Placement::Allowed : Placement::NoBoxes;
}

Game::Placement Game::CheckBoxPlacement(TileCoord cell) const {
    const auto availability = BoxAvailability();
    if (availability != Placement::Allowed) {
        return availability;
    }
    if (!m_grid.Contains(cell)) {
        return Placement::OutsideMap;
    }
    if (StructuresAt(cell).Any()) {
        return Placement::Occupied;
    }
    const auto& tile = m_grid.At(cell);
    if (tile.kind != TileKind::Path || !tile.boxAllowed || IsPortalCell(cell)) {
        return Placement::BoxSiteRequired;
    }
    if (EnemyOverlaps(cell, kBoxHalfWidth)) {
        return Placement::EnemyOccupied;
    }

    m_candidateRoutes.Rebuild(m_grid, Goals().data(), Goals().size(), m_boxes, &m_rocks, cell, m_stoneIndex.data());
    return RoutesAreSafe(m_candidateRoutes, cell) ? Placement::Allowed : Placement::RouteBlocked;
}

Game::Placement Game::PlaceBox(TileCoord cell) {
    const auto result = CheckBoxPlacement(cell);
    if (result == Placement::Allowed) {
        CheckedPush(m_boxes, cell);
        RefreshRouteFields();
    }
    return result;
}

bool Game::RetreatBox(TileCoord cell) {
    if (m_phase == Phase::Victory || m_phase == Phase::Defeat || !HasBox(cell)) {
        return false;
    }
    m_boxes.erase(std::find(m_boxes.begin(), m_boxes.end(), cell));
    RefreshRouteFields();
    return true;
}

void Game::RefreshRouteFields() {
    m_routes.Rebuild(m_grid, Goals().data(), Goals().size(), m_boxes, &m_rocks, std::nullopt, m_stoneIndex.data());
    RebuildBreachRoutes();
    for (auto& enemy : m_enemies) {
        if (enemy.inStasis || enemy.isFlying || enemy.IsAirdropping()) {
            continue;
        }
        const auto cell = m_grid.WorldToCell(enemy.position);
        auto cursor = enemy.nextWaypointIndex;
        if (!enemy.forced && cell && enemy.movementTarget != cell &&
            enemy.movementTarget != QueryStep(enemy, *cell, cursor, nullptr)) {
            enemy.breachProgress = 0.0F;
            // Turn at the center of the occupied cell to avoid cutting a blocked corner.
            enemy.movementTarget = cell;
        }
    }
}

void Game::StartWave() {
    if (!m_paused && (m_phase == Phase::Build || m_phase == Phase::Intermission)) {
        if (UsesLegacyWavePlan()) m_wave.Begin();
        m_phase = Phase::Wave;
    }
}

void Game::ForceEnvironment(EnvironmentState state, TideDirection tide) {
    m_environment.Force(state, tide);
    ResolvePads();
    RefreshBlocks();
    if (state != EnvironmentState::OriginiumStorm) {
        for (Tower& tower : m_towers) {
            tower.effects.stormTickProgress = 0.0;
        }
    }
}

bool Game::IsFlooded(TileCoord cell) const {
    return m_environment.State() == EnvironmentState::Tide && m_grid.Contains(cell) &&
           m_environment.WaterHeight() > m_grid.At(cell).height;
}

bool Game::IsEmpowered(const Enemy& enemy) const {
    const auto cell = m_grid.WorldToCell(enemy.position);
    return cell && m_environment.IsDark(*cell);
}

void Game::Update(float deltaSeconds) {
    if (m_paused || !(deltaSeconds > 0.0F) || !std::isfinite(deltaSeconds)) {
        return;
    }
    // Float inputs such as 100 x 0.01s can land just short of a whole tick.
    constexpr double kAccumulatorEps = 1.0e-7;
    const double accumulated = m_timeAccumulator + static_cast<double>(deltaSeconds) * m_speed;
    // Reject inputs so large that subtracting one tick would never make progress.
    if (accumulated - kLogicStepSeconds == accumulated) return;
    m_timeAccumulator = accumulated;
    while (m_timeAccumulator + kAccumulatorEps >= kLogicStepSeconds) {
        m_timeAccumulator = std::max(0.0, m_timeAccumulator - kLogicStepSeconds);
        Advance(static_cast<float>(kLogicStepSeconds));
        ++m_logicTick;
    }
}

void Game::Advance(float deltaSeconds) {
    m_terrainNoticeTime = std::max(0.0F, m_terrainNoticeTime - deltaSeconds);
    const auto decayFlash = [deltaSeconds](auto& entities) {
        for (auto& entity : entities) {
            entity.hitFlashRemaining = std::max(0.0F, entity.hitFlashRemaining - deltaSeconds);
        }
    };
    for (auto& e : m_enemies) {
        if (!e.SkipTimers(LogicTick()))
            e.hitFlashRemaining = std::max(0.0F, e.hitFlashRemaining - deltaSeconds);
    }
    decayFlash(m_towers);
    decayFlash(m_pillars);
    m_environment.Update(deltaSeconds);
    ResolvePads();
    UpdateResonance(deltaSeconds);
    UpdateTowerEffects(deltaSeconds);
    RefreshBlocks();
    UpdateEconomy(deltaSeconds);
    for (auto& falling : m_fallingEnemies) {
        falling.elapsed += deltaSeconds;
    }
    m_fallingEnemies.erase(std::remove_if(m_fallingEnemies.begin(), m_fallingEnemies.end(),
        [](const FallingEnemy& falling) { return falling.elapsed >= kPitFallSeconds; }),
        m_fallingEnemies.end());
    if (m_phase != Phase::Wave) {
        UpdateGoldenTiles(deltaSeconds);
        m_snowSkillWeight = std::max(0.0F, m_snowSkillWeight - 1.5F * deltaSeconds);
        if (m_phase == Phase::Build || m_phase == Phase::Intermission) {
            for (auto& tower : m_towers) {
                if (tower.m1Combat) td::StepTower(tower.combat, deltaSeconds, false, false, true);
            }
        }
        if (m_phase == Phase::Intermission && m_wave.TickBuild(deltaSeconds)) {
            StartWave();
        }
        return;
    }

    UpdatePillars(deltaSeconds);
    SpawnEnemies(deltaSeconds);
    // Batch 2: totem auras are refreshed once per tick before anything queries them.
    RefreshEnemyAuras();
    MoveProjectiles(deltaSeconds);
    MoveEnemies(deltaSeconds);
    SpawnDeathBursts();
    // M3: the 8-class layer advances strictly after positioning/blocking settles.
    UpdateTowersM1(deltaSeconds);
    if (m_bossTemplate >= 0) UpdateBoss(deltaSeconds);
    // M3 凛冬视觉权重：渲染层只读，绝不改环境状态
    {
        const float target = HasActiveWinterSource() ? 1.0F : 0.0F;
        const float rate = (target > m_snowSkillWeight) ? 2.5F : 1.5F;
        const float step = rate * deltaSeconds;
        m_snowSkillWeight = (target > m_snowSkillWeight)
            ? std::min(target, m_snowSkillWeight + step)
            : std::max(target, m_snowSkillWeight - step);
    }
    if (m_baseHealth == 0) {
        m_phase = Phase::Defeat;
        m_projectiles.clear();
    } else if (PendingSpawns() == 0 && m_enemies.empty() && m_pendingSplits.empty() && m_pendingBursts.empty()) {
        if (!UsesLegacyWavePlan()) {
            m_phase = (m_nextWave >= m_waveRuntimes.size()) ? Phase::Victory : Phase::Wave;
        } else {
            m_phase = m_wave.PrepareNext() ? Phase::Intermission : Phase::Victory;
        }
        m_projectiles.clear();
    } else if (!UsesLegacyWavePlan() && m_ruleset == TowerRuleset::Classes8) {
        // 阶段一：8 职业规则集下，攻击完全由 UpdateTowersM1 驱动，旧塔路不空转
    } else {
        FireTowers(deltaSeconds);
    }
}

void Game::CheatAddCost() {
    if (!IsPlaying()) return;
    m_cost = std::min(kMaxCost, m_cost + 99);
    if (m_cost == kMaxCost) m_costProgress = 0.0;
}

void Game::CheatFillSp() {
    if (!IsPlaying()) return;
    for (auto& tower : m_towers) {
        if (tower.m1Combat) tower.combat.sp = tower.combat.maxSp;
    }
}

void Game::CheatRestoreBaseHealth() {
    if (!IsPlaying() || m_baseHealth >= kCheatBaseHealth) return;
    m_maxBaseHealth = std::max(m_maxBaseHealth, kCheatBaseHealth);
    m_baseHealth = kCheatBaseHealth;
}

void Game::UpdateEconomy(float deltaSeconds) {
    if (m_phase == Phase::Victory || m_phase == Phase::Defeat) {
        return;
    }
    for (float& cooldown : m_redeploy) {
        if (m_ruleset == TowerRuleset::Classes8) {
            break; // 8 职业规则集下旧的 5 预设冷却不参与
        }
        cooldown = std::max(0.0F, cooldown - deltaSeconds);
    }
    TickM1Redeploy(deltaSeconds);
    if ((m_phase == Phase::Wave || m_phase == Phase::Intermission) && m_cost < kMaxCost) {
        m_costProgress += deltaSeconds;
        const int earned = static_cast<int>(std::min(std::floor(m_costProgress),
                                                     static_cast<double>(kMaxCost - m_cost)));
        m_cost += earned;
        m_costProgress = m_cost == kMaxCost ? 0.0 : m_costProgress - earned;
    }
}

void Game::UpdateTowerEffects(float deltaSeconds) {
    const bool storm = m_environment.State() == EnvironmentState::OriginiumStorm && IsPlaying();
    m_burntOut.clear();
    auto& burntOut = m_burntOut;
    for (Tower& tower : m_towers) {
        auto& effects = tower.effects;
        effects.frozenRemaining = std::max(0.0F, effects.frozenRemaining - deltaSeconds);
        // E1-B burn: accumulated fractionally, settled as integer health loss.
        if (tower.burnRemaining > 0.0F && IsPlaying()) {
            const float ticked = std::min(deltaSeconds, tower.burnRemaining);
            tower.burnRemaining = std::max(0.0F, tower.burnRemaining - deltaSeconds);
            if (tower.burnDps > 0.0F && ticked > 0.0F) {
                tower.burnDamageAccum += tower.burnDps * ticked;
                const int whole = static_cast<int>(std::floor(tower.burnDamageAccum));
                if (whole > 0) {
                    tower.burnDamageAccum -= static_cast<float>(whole);
                    tower.health = std::max(0, tower.health - whole);
                    tower.hitFlashRemaining = kHitFlashSeconds;
                    const glm::vec3 base = TowerBase(tower.placement.cell);
                    PushCombatVisualEvent({td::CombatVfxKind::TowerBurnTick, td::kInvalidEntity, tower.combat.id,
                                           base, base + glm::vec3{0.0F, 0.72F, 0.0F}, {0.0F, 1.0F, 0.0F},
                                           0.0F, 0.45F, 0, tower.IsFrozen() ? td::CombatVisualEvent::kVariant : std::uint8_t{0}});
                }
            }
            if (tower.burnRemaining <= 0.0F) {
                tower.CleanseBurn();
            }
            if (tower.health == 0) {
                CheckedPush(burntOut, tower.placement.cell);
            }
        }
        if (storm && TowerFloor(tower) == TileEffect::Heal) {
            AdvanceHealingInStorm(tower, deltaSeconds);
            continue;
        }
        if (IsPlaying()) {
            AdvanceTowerFloor(tower, deltaSeconds);
        }
        if (storm && tower.health > kStormMinHealth) {
            effects.stormTickProgress += deltaSeconds;
            const double ticks = std::floor(effects.stormTickProgress / kStormTickSeconds);
            const int damage = static_cast<int>(std::min(ticks,
                static_cast<double>(tower.health - kStormMinHealth)));
            tower.health -= damage;
            effects.stormTickProgress -= ticks * kStormTickSeconds;
        } else {
            effects.stormTickProgress = 0.0;
        }
    }
    for (const auto cell : burntOut) {
        if (RemoveTowerAt(cell)) {
            SetTerrainNotice("Tower burnt down");
        }
    }
}

void Game::SpawnEnemies(float deltaSeconds) {
    if (UsesLegacyWavePlan()) {
        m_wave.TickSpawns(deltaSeconds);
        const auto& groundSpawns = GroundSpawns();
        const auto& airSpawns = AirSpawns();
        while (const auto* spawn = m_wave.TakeSpawn()) {
            const bool airOnly = groundSpawns.empty() && !airSpawns.empty();
            const TileCoord spawnCell = !groundSpawns.empty()
                ? groundSpawns[m_defaultSpawnRoundRobin++ % groundSpawns.size()]
                : (airOnly ? airSpawns[m_defaultSpawnRoundRobin++ % airSpawns.size()] : kInvalidCell);
            if (!m_grid.Contains(spawnCell)) {
                continue;
            }
            Enemy enemy{m_nextEnemyId++, m_grid.CellCenter(spawnCell), std::nullopt};
            enemy.archetype = spawn->archetype;
            enemy.health = enemy.MaxHealth();
            enemy.baseWeight = spawn->weight;
            enemy.pitImmune = spawn->pitImmune || airOnly;
            enemy.isFlying = airOnly;
            if (airOnly) {
                enemy.position.y = FlyingCruiseHeight(enemy.position.x, enemy.position.z);
                enemy.movementTarget = ResolveFlyingGoalCell(enemy, spawnCell);
            } else {
                enemy.movementTarget = NextEnemyStep(enemy, spawnCell, false);
            }
            CheckedPush(m_enemies, std::move(enemy));
        }
        return;
    }

    UpdateStructuredWaves(deltaSeconds);
}

void Game::ApplyEnemyTemplate(Enemy& enemy, const EnemyTemplate& tpl) {
    enemy.isFlying = tpl.isFlying;
    enemy.archetype = EnemyArchetype::Regular;
    enemy.customMaxHp = std::max(1, tpl.maxHp);
    enemy.health = enemy.customMaxHp;
    enemy.customSpeed = std::clamp(tpl.moveSpeed, 0.25F, 8.0F);
    enemy.customAttack = std::max(1, tpl.attackDamage);
    enemy.customGoalDamage = std::max(1, tpl.goalDamage);
    enemy.baseWeight = std::clamp(tpl.baseWeight, 0, 5);
    enemy.pitImmune = tpl.pitImmune || tpl.isFlying;
    enemy.visualScale = std::clamp(tpl.scale, 0.5F, 2.0F);
    enemy.colorTint = tpl.colorTint;
    enemy.customVisual = tpl.visualVariant;
    enemy.nextWaypointIndex = 0;
    enemy.waypointWaitRemaining = 0.0F;
    // Batch 1 combat skeleton: template stats.
    enemy.defense = std::max(0, tpl.defense);
    enemy.artsResist = std::clamp(tpl.artsResist, 0, 95);
    enemy.hitCountHp = std::max(0, tpl.hitCountHp);
    enemy.remainingHits = enemy.hitCountHp;
    enemy.attackRange = std::max(0.0F, tpl.attackRange);
    enemy.attackInterval = std::max(0.1F, tpl.attackInterval);
    enemy.rangedCooldown = 0.0F;
    enemy.flightHeight = std::max(0.0F, tpl.flightHeight);
    enemy.deathrattle = tpl.deathrattle;
    enemy.splitCount = std::max(0, tpl.splitCount);
    enemy.splitTemplateIndex = tpl.splitTemplateIndex;
    enemy.explodeRadius = std::max(0.1F, tpl.explodeRadius);
    enemy.explodeDamage = std::max(0, tpl.explodeDamage);
    enemy.burnDps = std::max(0.0F, tpl.burnDps);
    enemy.burnDuration = std::max(0.0F, tpl.burnDuration);
    enemy.selfBleedPctPerSec = std::clamp(tpl.selfBleedPctPerSec, 0.0F, 1.0F);
    enemy.selfBleedAccum = 0.0F;
    enemy.silenced = false;
    enemy.deathrattleFired = false;
    // Batch 2: stealth / execution / refraction / overload / totem auras.
    enemy.intrinsicStealth = tpl.intrinsicStealth;
    enemy.auraStealth = false;
    enemy.openingStrikeMultiplier = std::max(1.0F, tpl.openingStrikeMultiplier);
    enemy.openingStrikeAvailable = enemy.openingStrikeMultiplier > 1.0F;
    enemy.executeChargeSeconds = std::max(0.0F, tpl.executeChargeSeconds);
    enemy.executeDamage = std::max(0, tpl.executeDamage);
    enemy.executeCooldown = std::max(0.5F, tpl.executeCooldown);
    enemy.executeCooldownRemaining = 0.0F;
    enemy.executeChargeElapsed = 0.0F;
    enemy.executeTargetCell.reset();
    enemy.executeTargetId = 0;
    enemy.refractionResistBonus = std::clamp(tpl.refractionResistBonus, 0, 95);
    enemy.refractionBroken = false;
    enemy.overloadWarmupSeconds = std::max(0.0F, tpl.overloadWarmupSeconds);
    enemy.overloadSpeedMult = std::max(1.0F, tpl.overloadSpeedMult);
    enemy.overloadAttackSpeedMult = std::max(1.0F, tpl.overloadAttackSpeedMult);
    enemy.overloadState = Enemy::OverloadState::Dormant;
    enemy.overloadWarmupRemaining = 0.0F;
    enemy.totemAura = tpl.totemAura;
    enemy.auraRadius = std::max(0.0F, tpl.auraRadius);
    enemy.auraHasteBonus = std::max(0.0F, tpl.auraHasteBonus);
    enemy.deflectDistance = std::max(0.5F, tpl.deflectDistance);
    enemy.deflectReduction = std::clamp(tpl.deflectReduction, 0.0F, 0.95F);
    enemy.auraHasteApplied = 0.0F;
    enemy.auraDeflectActive = false;
    enemy.auraDeflectDistance = enemy.deflectDistance;
    enemy.auraDeflectReduction = enemy.deflectReduction;
    // Batch 3: spatial linkage.
    enemy.canBreachObstacles = tpl.canBreachObstacles;
    enemy.meleeSplashOrthogonal = tpl.meleeSplashOrthogonal;
    enemy.meleeSplashMaxDeltaY = std::max(0.1F, tpl.meleeSplashMaxDeltaY);
    enemy.breachProgress = 0.0F;
    enemy.unblockable = tpl.unblockable;
    enemy.transportable = tpl.transportable;
    enemy.everTransported = false;
    enemy.inStasis = false;
    enemy.carriedById = 0;
    enemy.carrierCapacity = std::clamp(tpl.carrierCapacity, 0, Enemy::kMaxCarrierPassengers);
    enemy.carrierPickupRadius = std::max(0.2F, tpl.carrierPickupRadius);
    enemy.unloaded = false;
    enemy.passengers = {};
    enemy.passengerCount = 0;
}

void Game::SpawnScheduledEnemy(const ScheduledSpawn& item, int waveIndex) {
    const auto& groundSpawns = GroundSpawns();
    const auto& airSpawns = AirSpawns();
    const auto& templates = Templates();

    {
        const std::size_t tplIdx = static_cast<std::size_t>(
            std::clamp(item.templateIndex, 0, static_cast<int>(templates.size()) - 1));
        const EnemyTemplate& tpl = templates[tplIdx];

        const bool isAirdrop = (item.spawnType == SpawnSourceType::Airdrop);
        bool flying = tpl.isFlying || (item.spawnType == SpawnSourceType::Air);
        TileCoord spawnCell = kInvalidCell;
        if (isAirdrop) {
            spawnCell = (m_grid.Contains(item.dropCell) && CanAirdrop(m_grid.At(item.dropCell).kind))
                ? item.dropCell : kInvalidCell;
        } else if (item.spawnType == SpawnSourceType::Air && !airSpawns.empty()) {
            const std::size_t idx = static_cast<std::size_t>(
                std::clamp(item.spawnIndex, 0, static_cast<int>(airSpawns.size()) - 1));
            spawnCell = airSpawns[idx];
        } else if (!groundSpawns.empty()) {
            const std::size_t idx = static_cast<std::size_t>(
                std::clamp(item.spawnIndex, 0, static_cast<int>(groundSpawns.size()) - 1));
            spawnCell = groundSpawns[idx];
        } else if (!airSpawns.empty()) {
            const std::size_t idx = static_cast<std::size_t>(
                std::clamp(item.spawnIndex, 0, static_cast<int>(airSpawns.size()) - 1));
            spawnCell = airSpawns[idx];
            flying = true;
        }
        if (!m_grid.Contains(spawnCell)) {
            return;
        }

        Enemy enemy{m_nextEnemyId++, m_grid.CellCenter(spawnCell), std::nullopt};
        ApplyEnemyTemplate(enemy, tpl);
        enemy.pitImmune = enemy.pitImmune || flying;
        enemy.templateIndex = static_cast<int>(tplIdx);
        if (IsBoss(enemy)) enemy.isBossOrUnstoppable = true;
        enemy.isFlying = flying;
        enemy.pathMode = item.pathMode;
        enemy.targetGoalIndex = item.targetGoalIndex;
        enemy.groupIndex = item.groupIndex;
        enemy.waveIndex = waveIndex;
        enemy.isKeyTarget = item.isKeyTarget;
        enemy.moveActivationTime = item.moveActivationTime;
        enemy.attackActivationTime = item.attackActivationTime;
        enemy.abilityActivationTime = item.abilityActivationTime;
        enemy.unloadCell = item.unloadCell;

        const auto& goals = Goals();
        if (enemy.targetGoalIndex >= 0 && enemy.targetGoalIndex < static_cast<int>(goals.size())) {
            enemy.activeGoalCell = goals[static_cast<std::size_t>(enemy.targetGoalIndex)];
        }

        if (isAirdrop) {
            const glm::vec3 groundCenter = m_grid.CellCenter(spawnCell);
            enemy.airdropCell = spawnCell;
            enemy.airdropGroundY = flying
                ? EnemyCruiseHeight(enemy, groundCenter.x, groundCenter.z) : groundCenter.y;
            enemy.airdropRemaining = kAirdropSeconds;
            enemy.position = {groundCenter.x, enemy.airdropGroundY + kAirdropDropHeight, groundCenter.z};
            enemy.movementTarget.reset();
        } else if (enemy.isFlying) {
            enemy.position.y = EnemyCruiseHeight(enemy, enemy.position.x, enemy.position.z);
            if (enemy.pathMode == SpawnPathMode::Waypoints && !EnemyWaypoints(enemy).empty()) {
                enemy.movementTarget = EnemyWaypoints(enemy).front().cell;
            } else {
                enemy.movementTarget = ResolveFlyingGoalCell(enemy, spawnCell);
            }
        } else {
            if (enemy.pathMode == SpawnPathMode::Waypoints && !EnemyWaypoints(enemy).empty() &&
                EnemyWaypoints(enemy).front().cell == spawnCell) {
                enemy.movementTarget = spawnCell;
            } else {
                enemy.movementTarget = NextEnemyStep(enemy, spawnCell, false);
            }
        }
        CheckedPush(m_enemies, std::move(enemy));
    }
}

void Game::QueueDeathBurst(Enemy& enemy) {
    // Batch 3: a carrier dying to anything but the void first drops its cargo.
    if (enemy.carrierCapacity > 0 && enemy.lastDeathCause != DamageCause::VoidKill) {
        UnloadCarrierPassengers(enemy);
    }
    const bool legacySheep = enemy.customMaxHp == 0 && enemy.archetype == EnemyArchetype::Armored;
    const bool rattle = enemy.deathrattle != DeathrattleKind::None;
    if (!legacySheep && !rattle) {
        return;
    }
    // Silence, a void kill or a second pass never fires a death rattle.
    if (!CanFireDeathrattle(enemy)) {
        return;
    }
    enemy.deathrattleFired = true;

    if (legacySheep) {
        CheckedPush(m_pendingBursts, {enemy.position, enemy.waveIndex});
        PushCombatVisualEvent({td::CombatVfxKind::EnemySplitBurst, static_cast<td::EntityId>(enemy.id),
                               td::kInvalidEntity, enemy.position, enemy.position, {0.0F, 1.0F, 0.0F},
                               0.0F, 0.56F, static_cast<std::uint8_t>(kLambBurstCount), 0});
        return;
    }

    if (enemy.deathrattle == DeathrattleKind::Split) {
        PendingSplit split;
        split.origin = enemy.position;
        split.waveIndex = enemy.waveIndex;
        split.count = enemy.splitCount > 0 ? enemy.splitCount : kLambBurstCount;
        split.templateIndex = enemy.splitTemplateIndex;
        CheckedPush(m_pendingSplits, split);
        PushCombatVisualEvent({td::CombatVfxKind::EnemySplitBurst, static_cast<td::EntityId>(enemy.id),
                               td::kInvalidEntity, enemy.position, enemy.position, {0.0F, 1.0F, 0.0F},
                               0.0F, 0.56F, static_cast<std::uint8_t>(std::clamp(split.count, 1, 16)), 0});
        return;
    }

    if (enemy.deathrattle == DeathrattleKind::Explode) {
        if (enemy.explodeDamage <= 0 && enemy.burnDps <= 0.0F) {
            return;
        }
        const std::uint8_t burnFlag = (enemy.burnDuration > 0.0F && enemy.burnDps > 0.0F)
            ? td::CombatVisualEvent::kVariant : 0;
        PushCombatVisualEvent({td::CombatVfxKind::EnemyExplodeBurst, static_cast<td::EntityId>(enemy.id),
                               td::kInvalidEntity, enemy.position, enemy.position,
                               {enemy.explodeRadius, 1.0F, 0.0F}, 0.0F, 0.65F, 0, burnFlag});
        m_destroyed.clear();
        auto& destroyed = m_destroyed;
        const float radiusSquared = enemy.explodeRadius * enemy.explodeRadius;
        for (Tower& tower : m_towers) {
            const glm::vec3 center = m_grid.CellCenter(tower.placement.cell);
            const glm::vec2 delta{center.x - enemy.position.x, center.z - enemy.position.z};
            if (glm::dot(delta, delta) > radiusSquared) {
                continue;
            }
            tower.hitFlashRemaining = kHitFlashSeconds;
            if (enemy.explodeDamage > 0) {
                tower.health = std::max(0, tower.health - enemy.explodeDamage);
            }
            if (enemy.burnDuration > 0.0F && enemy.burnDps > 0.0F) {
                tower.burnRemaining = std::max(tower.burnRemaining, enemy.burnDuration);
                tower.burnDps = std::max(tower.burnDps, enemy.burnDps);
            }
            if (tower.health == 0) {
                CheckedPush(destroyed, tower.placement.cell);
            }
        }
        for (const auto cell : destroyed) {
            RemoveTowerAt(cell);
        }
        SetTerrainNotice(destroyed.empty() ? "Enemy self-destruct scorched the ground"
                                           : "Enemy self-destruct destroyed a tower");
    }
}

void Game::SpawnDeathBursts() {
    for (const auto& burst : m_pendingBursts) {
        const glm::vec3& origin = burst.origin;
        const int waveIndex = burst.waveIndex;
        const auto originCell = m_grid.WorldToCell(origin);
        auto target = originCell;
        if (originCell && !FindPortalEntry(*originCell)) target = NextEnemyCell(*originCell, m_routes);
        for (int i = 0; i < kLambBurstCount; ++i) {
            const float angle = 2.0F * kPi * static_cast<float>(i) /
                                static_cast<float>(kLambBurstCount) + 0.45F;
            const glm::vec3 offset{std::cos(angle) * kLambBurstRadius, 0.0F,
                                   std::sin(angle) * kLambBurstRadius};
            Enemy lamb{m_nextEnemyId++, origin + offset, target};
            lamb.archetype = EnemyArchetype::Lamb;
            lamb.health = lamb.MaxHealth();
            lamb.baseWeight = 1;
            lamb.waveIndex = waveIndex;
            // Small stagger so the three lambs pop out one after another.
            lamb.spawnBurstElapsed = -0.06F * static_cast<float>(i);
            lamb.spawnOrigin = origin;
            CheckedPush(m_enemies, lamb);
        }
    }
    m_pendingBursts.clear();

    if (!m_pendingSplits.empty()) {
        const auto& templates = Templates();
        for (const PendingSplit& split : m_pendingSplits) {
            const auto originCell = m_grid.WorldToCell(split.origin);
            const int count = std::clamp(split.count, 1, 16);
            const bool useTemplate = split.templateIndex >= 0 &&
                split.templateIndex < static_cast<int>(templates.size());
            for (int i = 0; i < count; ++i) {
                const float angle = 2.0F * kPi * static_cast<float>(i) / static_cast<float>(count) + 0.45F;
                const glm::vec3 offset{std::cos(angle) * kLambBurstRadius, 0.0F,
                                       std::sin(angle) * kLambBurstRadius};
                Enemy child{m_nextEnemyId++, split.origin + offset, std::nullopt};
                if (useTemplate) {
                    const EnemyTemplate& tpl = templates[static_cast<std::size_t>(split.templateIndex)];
                    ApplyEnemyTemplate(child, tpl);
                    child.templateIndex = split.templateIndex;
                    // Capacity is proven for one generation of children only.
                    child.deathrattle = DeathrattleKind::None;
                    child.splitCount = 0;
                    child.splitTemplateIndex = -1;
                } else {
                    child.archetype = EnemyArchetype::Lamb;
                    child.health = child.MaxHealth();
                    child.baseWeight = 1;
                }
                child.waveIndex = split.waveIndex;
                if (originCell) {
                    if (child.isFlying) {
                        child.position.y = EnemyCruiseHeight(child, child.position.x, child.position.z);
                        child.movementTarget = ResolveFlyingGoalCell(child, *originCell);
                    } else {
                        child.movementTarget = NextEnemyStep(child, *originCell, false);
                    }
                }
                child.spawnBurstElapsed = -0.06F * static_cast<float>(i);
                child.spawnOrigin = split.origin;
                CheckedPush(m_enemies, std::move(child));
            }
        }
        m_pendingSplits.clear();
    }
}

void Game::MoveEnemies(float deltaSeconds) {
    int breachDamage = 0;
    for (Enemy& enemy : m_enemies) {
        // Batch 3: cargo held in Stasis is fully frozen — no timers, no DoT, no AI.
        if (enemy.SkipTimers(LogicTick()) || enemy.health <= 0) {
            continue;
        }
        enemy.blockedFeedback = std::max(0.0F, enemy.blockedFeedback - deltaSeconds);
        enemy.stunnedRemaining = std::max(0.0F, enemy.stunnedRemaining - deltaSeconds);
        // All decisions in this tick see the same freeze state, including the last
        // covered tick. Spawn and airdrop early exits must also consume the timer.
        struct FreezeTick {
            Enemy& target;
            float dt;
            ~FreezeTick() {
                target.freezeRemaining -= dt;
                if (target.freezeRemaining < 1.0e-6F) target.freezeRemaining = 0.0F;
            }
        } freezeTick{enemy, deltaSeconds};
        // M2 双刃祈愿：4s 后整体失效，共鸣标记同步清除
        if (enemy.prayer.remainingTime > 0.0F) {
            enemy.prayer.remainingTime = std::max(0.0F, enemy.prayer.remainingTime - deltaSeconds);
            if (enemy.prayer.remainingTime <= 0.0F) {
                enemy.prayer.mode = td::PrayerMode::None;
                enemy.prayer.sourceId = 0;
                enemy.resonantMarked = false;
            }
        }
        if (enemy.spawnBurstElapsed < kEnemySpawnBurstSeconds) {
            enemy.spawnBurstElapsed = std::min(kEnemySpawnBurstSeconds,
                                               enemy.spawnBurstElapsed + deltaSeconds);
            continue;
        }
        // E2 self-bleed: drains a max-HP percentage directly, ignoring defence and
        // arts resistance. The accumulator keeps the integer health loss smooth.
        // Freshly spawned enemies get one frame of grace so their spawn frame never
        // already costs health.
        const bool spawnGrace = !(enemy.ageSeconds > 0.0F);
        enemy.ageSeconds += deltaSeconds;
        if (!spawnGrace && enemy.selfBleedPctPerSec > 0.0F && enemy.health > 0 &&
            enemy.ActiveWaveTime(m_waveClock) >= static_cast<double>(enemy.abilityActivationTime)) {
            enemy.selfBleedAccum += static_cast<float>(enemy.MaxHealth()) *
                                    enemy.selfBleedPctPerSec * deltaSeconds;
            while (enemy.selfBleedAccum >= 1.0F && enemy.health > 0) {
                enemy.selfBleedAccum -= 1.0F;
                ApplyDamage(enemy, DamageEvent{0, enemy.position, 1.0F, DamageType::True,
                                                  DamageCause::SelfBleed, false});
            }
        }
        // Batch 2: overload warm-up and charged execution tick every frame.
        if (!spawnGrace && enemy.AbilityReady(m_waveClock)) {
            UpdateEnemyAbilities(enemy, deltaSeconds);
        }
        float moveDelta = deltaSeconds;
        if (enemy.airdropRemaining > 0.0F) {
            const float dropStep = std::min(moveDelta, enemy.airdropRemaining);
            enemy.airdropRemaining = std::max(0.0F, enemy.airdropRemaining - dropStep);
            moveDelta -= dropStep;
            const float progress = 1.0F - enemy.airdropRemaining / kAirdropSeconds;
            enemy.position.y = enemy.airdropGroundY + kAirdropDropHeight * (1.0F - progress * progress);
            if (enemy.airdropRemaining > 0.0F) {
                continue;
            }
            const auto landing = LandingCell(enemy.airdropCell, m_routes, std::nullopt);
            if (!landing) throw std::logic_error("protected airdrop landing lost");
            enemy.airdropCell = *landing;
            const glm::vec3 landedCenter = m_grid.CellCenter(enemy.airdropCell);
            if (!enemy.isFlying) enemy.airdropGroundY = landedCenter.y;
            enemy.position = {landedCenter.x, enemy.airdropGroundY, landedCenter.z};
            if (enemy.isFlying) {
                if (enemy.pathMode == SpawnPathMode::Waypoints && !EnemyWaypoints(enemy).empty()) {
                    enemy.movementTarget = EnemyWaypoints(enemy).front().cell;
                } else {
                    enemy.movementTarget = ResolveFlyingGoalCell(enemy, enemy.airdropCell);
                }
            } else {
                if (enemy.pathMode == SpawnPathMode::Waypoints && !EnemyWaypoints(enemy).empty() &&
                    EnemyWaypoints(enemy).front().cell == enemy.airdropCell) {
                    enemy.movementTarget = enemy.airdropCell;
                } else {
                    enemy.movementTarget = NextEnemyStep(enemy, enemy.airdropCell, false);
                }
                if (const auto* tower = FindTower(enemy.airdropCell)) {
                    TryAssignBlock(enemy, *tower);
                }
            }
        }
        // B4/E3 ranged attack: taunting towers first, otherwise the most recently
        // deployed tower inside the horizontal range.
        if (enemy.attackRange > 0.0F && enemy.AttackReady(m_waveClock) && !enemy.blockedBy) {
            const float attackRate = enemy.IsOverloaded() ? enemy.overloadAttackSpeedMult : 1.0F;
            enemy.rangedCooldown = std::max(0.0F, enemy.rangedCooldown - deltaSeconds * attackRate);
            if (enemy.rangedCooldown <= 0.0F) {
                Tower* best = nullptr;
                const float rangeSquared = enemy.attackRange * enemy.attackRange;
                for (Tower& tower : m_towers) {
                    const glm::vec3 center = m_grid.CellCenter(tower.placement.cell);
                    const glm::vec2 delta{center.x - enemy.position.x, center.z - enemy.position.z};
                    if (glm::dot(delta, delta) > rangeSquared) {
                        continue;
                    }
                    if (best == nullptr) {
                        best = &tower;
                    } else if (tower.taunting != best->taunting) {
                        if (tower.taunting) best = &tower;
                    } else if (tower.deployOrder > best->deployOrder) {
                        best = &tower;
                    }
                }
                if (best != nullptr) {
                    const TileCoord cell = best->placement.cell;
                    const glm::vec3 from = EnemyDisplayPosition(enemy) + glm::vec3{0.0F, 0.48F, 0.0F};
                    const glm::vec3 to = TowerBase(cell) + glm::vec3{0.0F, 0.52F, 0.0F};
                    const std::uint8_t heavy = enemy.attackInterval >= 2.5F ? td::CombatVisualEvent::kVariant : 0;
                    PushCombatVisualEvent({td::CombatVfxKind::EnemyRangedShot, static_cast<td::EntityId>(enemy.id),
                                           best->combat.id, from, to, {0.0F, 1.0F, 0.0F}, 0.0F, 0.34F, 0, heavy});
                    best->hitFlashRemaining = kHitFlashSeconds;
                    best->health = std::max(0, best->health - EnemyAttack(enemy));
                    const bool destroyed = best->health == 0;
                    enemy.rangedCooldown = enemy.attackInterval;
                    if (destroyed) {
                        RemoveTowerAt(cell);
                        SetTerrainNotice("Tower defeated by ranged fire");
                    }
                }
            }
        }
        const auto needsUnload = [&](TileCoord target) {
            return enemy.carrierCapacity && !enemy.unloaded && enemy.unloadCell == target &&
                enemy.nextWaypointIndex >= EnemyWaypoints(enemy).size();
        };
        // A carrier may spawn, land or be recalled directly onto its stop.
        // Process it before walking away, including when movement has not activated.
        if (enemy.carrierCapacity && !enemy.unloaded && !enemy.forced &&
            enemy.waypointWaitRemaining <= 0 && enemy.unloadCell != kInvalidCell &&
            needsUnload(enemy.unloadCell)) {
            const auto d = enemy.position - m_grid.CellCenter(enemy.unloadCell);
            if (d.x * d.x + d.z * d.z < 1e-8F) {
                if (enemy.AbilityReady(m_waveClock)) UnloadCarrierPassengers(enemy);
                else enemy.movementTarget = enemy.unloadCell;
            }
        }
        const float forcedMotionDelta = moveDelta;
        const float unused = enemy.forced && enemy.health > 0
            ? AdvanceForcedMotion(enemy, forcedMotionDelta) : forcedMotionDelta;
        const float autonomousMoveDelta = enemy.CanMoveAutonomously() &&
            enemy.ActiveWaveTime(m_waveClock) >= static_cast<double>(enemy.moveActivationTime) ? unused : 0.0F;
        if (autonomousMoveDelta == 0 && unused > 0.0F && !enemy.isFlying && enemy.health > 0) {
            if (const auto cell = m_grid.WorldToCell(enemy.position))
                AdvanceEnemyFloor(enemy, m_grid.At(*cell).effect, unused);
        }
        const bool slowed = enemy.slowedRemaining > 0.0F;
        enemy.slowedRemaining = std::max(0.0F, enemy.slowedRemaining - deltaSeconds);
        // M2 双刃祈愿：禁律 -40% / 浮律 +25%（与其它因子的乘法叠加、20% 保底）
        const float prayerFactor = enemy.prayer.remainingTime > 0.0F
            ? td::ComputeAutonomousMoveSpeed(1.0F, false, enemy.prayer, false) : 1.0F;
        const float baseSpeed = (enemy.customSpeed > 0.0F
            ? enemy.customSpeed : EnemyStatsOf(enemy.archetype).speed) *
            (enemy.IsOverloaded() ? enemy.overloadSpeedMult : 1.0F) *
            (1.0F + enemy.auraHasteApplied) * prayerFactor;

        if (enemy.isFlying) {
            float remaining = autonomousMoveDelta;
            while (remaining > 0.0F && enemy.health > 0 && (enemy.movementTarget || enemy.waypointWaitRemaining > 0.0F)) {
                if (enemy.waypointWaitRemaining > 0.0F) {
                    const float waited = std::min(remaining, enemy.waypointWaitRemaining);
                    enemy.waypointWaitRemaining -= waited;
                    remaining -= waited;
                    const float targetY = EnemyCruiseHeight(enemy, enemy.position.x, enemy.position.z);
                    enemy.position.y += (targetY - enemy.position.y) * std::min(1.0F, waited * 8.0F);
                    if (enemy.waypointWaitRemaining > 0.0F || !enemy.movementTarget) {
                        break;
                    }
                }
                const TileCoord target = *enemy.movementTarget;
                const glm::vec3 center = m_grid.CellCenter(target);
                const glm::vec2 offsetXZ{center.x - enemy.position.x, center.z - enemy.position.z};
                const float distance = glm::length(offsetXZ);
                constexpr float epsilon = 0.001F;
                auto arriveFlying = [&]() {
                    enemy.position.x = center.x;
                    enemy.position.z = center.z;
                    if (needsUnload(target)) {
                        if (!enemy.AbilityReady(m_waveClock)) {
                            remaining = 0;
                            return;
                        }
                        UnloadCarrierPassengers(enemy);
                    }
                    if (enemy.pathMode == SpawnPathMode::Waypoints &&
                        enemy.nextWaypointIndex < EnemyWaypoints(enemy).size() &&
                        EnemyWaypoints(enemy)[enemy.nextWaypointIndex].cell == target) {
                        enemy.waypointWaitRemaining = std::max(0.0F, EnemyWaypoints(enemy)[enemy.nextWaypointIndex].waitSeconds);
                        ++enemy.nextWaypointIndex;
                        if (enemy.nextWaypointIndex < EnemyWaypoints(enemy).size()) {
                            enemy.movementTarget = EnemyWaypoints(enemy)[enemy.nextWaypointIndex].cell;
                        } else {
                            enemy.movementTarget = ResolveFlyingGoalCell(enemy, target);
                        }
                    } else {
                        enemy.movementTarget = target == enemy.unloadCell
                            ? ResolveFlyingGoalCell(enemy, target) : std::nullopt;
                    }
                };
                if (distance <= epsilon) {
                    arriveFlying();
                    continue;
                }
                float speed = baseSpeed * (slowed ? kSlowSpeed : 1.0F);
                if (m_environment.State() == EnvironmentState::Freeze) {
                    speed *= kFrozenEnemySpeed;
                }
                const float step = std::min(distance, speed * remaining);
                const float spent = step / speed;
                remaining -= spent;
                const glm::vec2 dirXZ = offsetXZ / distance;
                enemy.position.x += dirXZ.x * step;
                enemy.position.z += dirXZ.y * step;
                const float targetY = EnemyCruiseHeight(enemy, enemy.position.x, enemy.position.z);
                enemy.position.y += (targetY - enemy.position.y) * std::min(1.0F, spent * 8.0F);
                if (distance - step <= epsilon) {
                    arriveFlying();
                }
            }
        } else {
            float remaining = autonomousMoveDelta;
            while (remaining > 0.0F && enemy.health > 0 && (enemy.movementTarget || enemy.waypointWaitRemaining > 0.0F)) {
                if (enemy.waypointWaitRemaining > 0.0F) {
                    const float waited = std::min(remaining, enemy.waypointWaitRemaining);
                    enemy.waypointWaitRemaining -= waited;
                    remaining -= waited;
                    if (const auto cell = m_grid.WorldToCell(enemy.position)) {
                        if (!AdvanceBlocking(enemy, *cell, waited)) {
                            AdvanceEnemyFloor(enemy, m_grid.At(*cell).effect, waited);
                        }
                    }
                    if (enemy.waypointWaitRemaining > 0.0F || !enemy.movementTarget) {
                        break;
                    }
                }
                // A new target can appear midway through this tick.
                if (remaining <= 0 || !enemy.movementTarget) break;
                if (enemy.canBreachObstacles && TryBreachObstacle(enemy, remaining)) break;
                const TileCoord target = *enemy.movementTarget;
                const glm::vec3 center = m_grid.CellCenter(target);
                const glm::vec3 offset = center - enemy.position;
                const float distance = glm::length(offset);
                constexpr float epsilon = 0.00005F;
                auto arriveAtTarget = [&]() {
                    if (const auto* portal = FindPortalEntry(target)) {
                        enemy.position = center;
                        enemy.blockedBy.reset();
                        const auto& path = EnemyWaypoints(enemy);
                        while (enemy.pathMode == SpawnPathMode::Waypoints && enemy.nextWaypointIndex < path.size() &&
                               path[enemy.nextWaypointIndex].cell == target) {
                            enemy.waypointWaitRemaining += path[enemy.nextWaypointIndex++].waitSeconds;
                        }
                        if (enemy.waypointWaitRemaining > 0) return;
                        if (needsUnload(target)) {
                            if (!enemy.AbilityReady(m_waveClock)) return;
                            UnloadCarrierPassengers(enemy);
                        }
                        enemy.position = m_grid.CellCenter(portal->exitCell);
                        ++enemy.teleportGeneration;
                        // Teleporting breaks an in-flight execution charge.
                        InterruptExecute(enemy);
                        enemy.movementTarget = NextEnemyStep(enemy, portal->exitCell, true);
                    } else {
                        enemy.position = center;
                        enemy.movementTarget = NextEnemyStep(enemy, target, true);
                        if (needsUnload(target)) {
                            if (!enemy.AbilityReady(m_waveClock)) enemy.movementTarget = target;
                            else UnloadCarrierPassengers(enemy);
                        }
                    }
                };
                if (distance <= epsilon) {
                    arriveAtTarget();
                    if (needsUnload(target) && !enemy.AbilityReady(m_waveClock)) break;
                    continue;
                }
                const glm::vec3 direction = offset / distance;
                // Sample just ahead so crossing a boundary changes effects in either direction.
                const auto cell = enemy.blockedBy.value_or(
                    m_grid.WorldToCell(enemy.position + direction * epsilon).value_or(target));
                if (AdvanceBlocking(enemy, cell, remaining)) {
                    remaining = 0; // AdvanceBlocking consumed the entire interval.
                    break;
                }
                const auto effect = m_grid.At(cell).effect;
                float speed = baseSpeed * (slowed ? kSlowSpeed : 1.0F);
                if (m_environment.State() == EnvironmentState::Freeze) {
                    speed *= kFrozenEnemySpeed;
                } else if (IsFlooded(cell)) {
                    speed *= kFloodedSpeed;
                } else if (m_environment.IsDark(cell)) {
                    speed *= kDarkSpeed;
                }
                if (effect == TileEffect::Haste) {
                    speed *= kHasteEnemySpeed;
                }
                const float toBorder = m_grid.TileSize() * 0.5F -
                                       glm::dot(enemy.position - m_grid.CellCenter(cell), direction);
                const float step = std::min({distance, std::max(epsilon, toBorder), speed * remaining});
                const float spent = step / speed;
                AdvanceEnemyFloor(enemy, effect, spent);
                remaining -= spent;
                if (distance - step <= epsilon) {
                    arriveAtTarget();
                } else {
                    enemy.position += direction * step;
                }
            }
            // Idle, breaching or waiting at the unload point consumes only
            // the unspent portion of the autonomous interval.
            if (remaining > 0 && enemy.health > 0)
                AdvanceEnemyFloor(enemy, EnemyFloor(enemy), remaining);
        }

        const auto curCell = m_grid.WorldToCell(enemy.position);
        // Batch 3: carriers pick up transportable enemies they walk past.
        if (enemy.carrierCapacity > 0 && !enemy.unloaded && enemy.AbilityReady(m_waveClock) && !enemy.IsAirdropping() &&
            enemy.FreePassengerSlots() > 0) {
            UpdateCarrierBoarding(enemy);
        }
        const bool reachedGoal = !enemy.IsAirdropping() && !enemy.movementTarget &&
                                 enemy.waypointWaitRemaining <= 0.0F &&
                                 curCell && IsGoalCell(*curCell);
        if (enemy.health == 0) {
            if (enemy.lastDeathCause == DamageCause::VoidKill) continue;
            ++m_kills;
            RecordDeath(enemy);
            const std::uint8_t deathStyle = enemy.IsFrozen() ? 1 : 0;
            PushCombatVisualEvent({td::CombatVfxKind::EnemyDeath, static_cast<td::EntityId>(enemy.id),
                                   enemy.killingOwnerId, EnemyDisplayPosition(enemy), enemy.position,
                                   enemy.colorTint, 0.0F, 0.55F, deathStyle,
                                   enemy.isBossOrUnstoppable ? td::CombatVisualEvent::kCritical : std::uint8_t{0}});
            AwardTowerBounty(enemy);
            QueueDeathBurst(enemy);
        } else if (reachedGoal) {
            breachDamage += (enemy.customGoalDamage > 0 ? enemy.customGoalDamage : EnemyAttack(enemy));
            // A loaded carrier leaks its whole cargo through the blue gate too.
            if (enemy.carrierCapacity > 0 && enemy.passengerCount > 0) {
                for (int pi = 0; pi < enemy.passengerCount; ++pi) {
                    const std::uint32_t pid = enemy.passengers[static_cast<std::size_t>(pi)];
                    auto carried = std::find_if(m_enemies.begin(), m_enemies.end(),
                        [pid](const Enemy& other) { return other.id == pid; });
                    if (carried == m_enemies.end() || carried->health <= 0) {
                        continue;
                    }
                    breachDamage += (carried->customGoalDamage > 0 ? carried->customGoalDamage
                                                                  : EnemyAttack(*carried));
                    carried->health = 0;
                    carried->inStasis = false;
                    carried->lastDeathCause = DamageCause::DirectAttack;
                }
                enemy.passengerCount = 0;
                enemy.passengers = {};
            }
        }
    }

    // A passenger can precede its carrier and have already skipped this tick.
    // Settle the entire void casualty group once before stable compaction.
    for (auto& enemy : m_enemies) {
        if (enemy.health != 0 || enemy.lastDeathCause != DamageCause::VoidKill) continue;
        ++m_kills;
        RecordDeath(enemy);
        PushCombatVisualEvent({td::CombatVfxKind::EnemyDeath, static_cast<td::EntityId>(enemy.id),
                               enemy.killingOwnerId, enemy.position, enemy.position,
                               enemy.colorTint, 0.0F, 0.62F, 2, 0});
        AwardTowerBounty(enemy);
    }

    const auto removed = std::remove_if(m_enemies.begin(), m_enemies.end(),
        [this](const Enemy& enemy) {
            const auto curCell = m_grid.WorldToCell(enemy.position);
            return enemy.health == 0 ||
                   (!enemy.SkipTimers(LogicTick()) && !enemy.IsAirdropping() && !enemy.movementTarget &&
                    enemy.waypointWaitRemaining <= 0.0F &&
                    curCell && IsGoalCell(*curCell));
        });
    m_baseHealth = std::max(0, m_baseHealth - breachDamage);
    m_enemies.erase(removed, m_enemies.end());
}

bool Game::ApplyDamage(std::uint32_t id, int damage) {
    if (damage <= 0) return false;
    const auto found = std::find_if(m_enemies.begin(), m_enemies.end(),
        [id](const Enemy& e) { return e.id == id && e.health > 0; });
    if (found == m_enemies.end()) return false;
    return ApplyDamage(*found, {0, found->position, static_cast<float>(damage),
                                DamageType::Physical, DamageCause::DirectAttack, true});
}

// Batch 1 combat skeleton: single settlement point for typed damage. Defence,
// arts resistance, the 5% floor, E9 hit-count health and void kills all resolve
// here so gameplay, VFX and tests observe the same numbers.
bool Game::ApplyDamage(std::uint32_t id, const DamageEvent& event) {
    const auto found = std::find_if(m_enemies.begin(), m_enemies.end(),
        [id](const Enemy& enemy) { return enemy.id == id && enemy.health > 0; });
    if (found == m_enemies.end()) {
        return false;
    }
    return ApplyDamage(*found, event);
}

bool Game::ApplyDamage(Enemy& enemy, const DamageEvent& event) {
    if (enemy.health <= 0) return false;
    // Batch 3: cargo in Stasis is immune to every damage source.
    if (enemy.inStasis) {
        return false;
    }

    if (event.cause == DamageCause::VoidKill) {
        enemy.lastDamageOwnerId = enemy.killingOwnerId = event.damageOwnerId;
        enemy.health = 0;
        enemy.remainingHits = 0;
        enemy.lastDeathCause = DamageCause::VoidKill;
        // A carrier falling into the void takes its whole load with it.
        KillCarrierPassengers(enemy, DamageCause::VoidKill);
        return true;
    }
    if (enemy.hitCountHp > 0) {
        if (!event.countsAsHit) {
            return true; // Pure push / pull never consumes a hit-count shield.
        }
        enemy.lastDamageOwnerId = event.damageOwnerId;
        enemy.remainingHits = std::max(0, enemy.remainingHits - 1);
        const int projected = enemy.remainingHits > 0
            ? std::max(1, (enemy.MaxHealth() * enemy.remainingHits + enemy.hitCountHp - 1) /
                          enemy.hitCountHp)
            : 0;
        enemy.health = std::min(enemy.health, projected);
        enemy.hitFlashRemaining = kHitFlashSeconds;
        if (enemy.health == 0) {
            enemy.killingOwnerId = event.damageOwnerId;
            enemy.lastDeathCause = event.cause;
        }
        return true;
    }

    float finalDamage = 0.0F;
    if (event.cause == DamageCause::SelfBleed || event.type == DamageType::True) {
        finalDamage = event.rawAmount;
    } else if (event.type == DamageType::Arts) {
        // E6: refraction only pads the arts resistance; breaking it keeps the base value.
        const float resist = static_cast<float>(enemy.EffectiveArtsResist());
        finalDamage = event.rawAmount * std::max(0.05F, 1.0F - resist / 100.0F);
    } else {
        const int defense = enemy.customMaxHp > 0 ? enemy.defense : EnemyStatsOf(enemy.archetype).armor;
        // M3: 狙击精准/贯穿超载按比例无视护甲
        const float ignore = std::clamp(event.armorIgnoreRatio, 0.0F, 1.0F);
        const float effectiveArmor =
            std::max(0.0F, static_cast<float>(defense) * (1.0F - ignore));
        finalDamage = std::max(event.rawAmount * 0.05F, event.rawAmount - effectiveArmor);
    }
    // E11: deflection is resolved on the true 3D distance from the damage origin.
    if (event.cause != DamageCause::SelfBleed && event.type != DamageType::True &&
        enemy.auraDeflectActive &&
        glm::distance(event.damageOriginPos, enemy.position) > enemy.auraDeflectDistance) {
        finalDamage *= 1.0F - std::clamp(enemy.auraDeflectReduction, 0.0F, 0.95F);
        const glm::vec3 toOrigin = event.damageOriginPos - enemy.position;
        const float len2 = glm::dot(toOrigin, toOrigin);
        const glm::vec3 dir = len2 > 1.0e-6F ? toOrigin * (1.0F / std::sqrt(len2)) : glm::vec3{0.0F, 1.0F, 0.0F};
        PushCombatVisualEvent({td::CombatVfxKind::EnemyDeflectTrigger, event.damageOwnerId,
                               static_cast<td::EntityId>(enemy.id), EnemyDisplayPosition(enemy),
                               event.damageOriginPos, dir, 0.0F, 0.38F, 0, 0});
    }
    const int applied = std::max(1, static_cast<int>(std::lround(finalDamage)));
    enemy.lastDamageOwnerId = event.damageOwnerId;
    enemy.health = std::max(0, enemy.health - applied);
    enemy.hitFlashRemaining = kHitFlashSeconds;
    // E8: the first real hit arms the overload warm-up; self bleed never does.
    if (applied > 0 && event.cause != DamageCause::SelfBleed &&
        enemy.ActiveWaveTime(m_waveClock) >= enemy.abilityActivationTime &&
        enemy.overloadWarmupSeconds > 0.0F &&
        enemy.overloadState == Enemy::OverloadState::Dormant) {
        enemy.overloadState = Enemy::OverloadState::WarmingUp;
        enemy.overloadWarmupRemaining = enemy.overloadWarmupSeconds;
    }
    if (enemy.health == 0) {
        enemy.killingOwnerId = event.damageOwnerId;
        enemy.lastDeathCause = event.cause;
    }
    return true;
}

bool Game::SetEnemySilenced(std::uint32_t id, bool silenced) {
    const auto found = std::find_if(m_enemies.begin(), m_enemies.end(),
        [id](const Enemy& enemy) { return enemy.id == id && enemy.health > 0; });
    if (found == m_enemies.end()) {
        return false;
    }
    found->silenced = silenced;
    if (silenced) {
        // Batch 2: silence both interrupts a charge (E5) and shatters refraction (E6).
        if (found->refractionResistBonus > 0 && !found->refractionBroken) {
            found->refractionBroken = true;
            PushCombatVisualEvent({td::CombatVfxKind::EnemyRefractionShatter, static_cast<td::EntityId>(found->id),
                                   td::kInvalidEntity, EnemyDisplayPosition(*found), found->position,
                                   {0.0F, 1.0F, 0.0F}, 0.0F, 0.52F, 0, 0});
        }
        InterruptExecute(*found);
    }
    return true;
}

bool Game::SetEnemyFrozen(std::uint32_t id, float seconds) {
    const auto found = std::find_if(m_enemies.begin(), m_enemies.end(),
        [id](const Enemy& enemy) { return enemy.id == id && enemy.health > 0; });
    if (found == m_enemies.end()) {
        return false;
    }
    if (!std::isfinite(seconds)) return false;
    if (seconds > 0.0F) ApplyEnemyFreeze(*found, seconds);
    else found->freezeRemaining = 0.0F;
    return true;
}

void Game::ApplyEnemyFreeze(Enemy& enemy, float seconds) {
    enemy.freezeRemaining = std::max(enemy.freezeRemaining, seconds);
    if (enemy.refractionResistBonus > 0 && !enemy.refractionBroken) {
        enemy.refractionBroken = true;
        PushCombatVisualEvent({td::CombatVfxKind::EnemyRefractionShatter, static_cast<td::EntityId>(enemy.id),
                               td::kInvalidEntity, EnemyDisplayPosition(enemy), enemy.position,
                               {0.0F, 1.0F, 0.0F}, 0.0F, 0.52F, 0, td::CombatVisualEvent::kVariant});
    }
    InterruptExecute(enemy);
}

bool Game::IsEnemyStealthed(std::uint32_t id) const {
    const Enemy* enemy = FindEnemy(id);
    return enemy != nullptr && enemy->IsStealthed();
}

void Game::InterruptExecute(Enemy& enemy) {
    if (!enemy.executeTargetCell) {
        return;
    }
    const glm::vec3 targetPos = TowerBase(*enemy.executeTargetCell);
    PushCombatVisualEvent({td::CombatVfxKind::EnemyExecuteInterrupt, static_cast<td::EntityId>(enemy.id),
                           enemy.executeTargetId, EnemyDisplayPosition(enemy), targetPos,
                           {0.0F, 1.0F, 0.0F}, 0.0F, 0.40F, 0, 0});
    enemy.executeTargetCell.reset();
    enemy.executeTargetId = 0;
    enemy.executeChargeElapsed = 0.0F;
    enemy.executeCooldownRemaining = enemy.executeCooldown;
}

void Game::RefreshEnemyAuras() {
    for (Enemy& enemy : m_enemies) {
        enemy.auraStealth = false;
        enemy.auraHasteApplied = 0.0F;
        enemy.auraDeflectActive = false;
    }
    for (const Enemy& totem : m_enemies) {
        if (totem.health <= 0 || totem.totemAura == TotemAuraKind::None) {
            continue;
        }
        if (totem.IsAirdropping() || totem.silenced || totem.inStasis) {
            continue;
        }
        if (totem.ActiveWaveTime(m_waveClock) < static_cast<double>(totem.abilityActivationTime)) {
            continue;
        }
        for (Enemy& target : m_enemies) {
            if (target.id == totem.id || target.health <= 0 || target.inStasis) {
                continue;
            }
            // Totems never shield each other with stealth or deflect.
            if (target.totemAura != TotemAuraKind::None &&
                (totem.totemAura == TotemAuraKind::Stealth ||
                 totem.totemAura == TotemAuraKind::Deflect)) {
                continue;
            }
            const bool global = totem.totemAura == TotemAuraKind::Haste && totem.auraRadius <= 0.0F;
            if (!global) {
                const glm::vec2 offset{target.position.x - totem.position.x,
                                       target.position.z - totem.position.z};
                if (glm::dot(offset, offset) > totem.auraRadius * totem.auraRadius) {
                    continue;
                }
            }
            switch (totem.totemAura) {
                case TotemAuraKind::Haste:
                    target.auraHasteApplied = std::max(target.auraHasteApplied, totem.auraHasteBonus);
                    break;
                case TotemAuraKind::Stealth:
                    target.auraStealth = true;
                    break;
                case TotemAuraKind::Deflect:
                    if (!target.auraDeflectActive ||
                        totem.deflectReduction > target.auraDeflectReduction) {
                        target.auraDeflectActive = true;
                        target.auraDeflectDistance = totem.deflectDistance;
                        target.auraDeflectReduction = totem.deflectReduction;
                    }
                    break;
                case TotemAuraKind::None:
                    break;
            }
        }
    }
}

void Game::UpdateEnemyAbilities(Enemy& enemy, float deltaSeconds) {
    // E8: one hit starts a one-shot warm-up that ends in permanent overload.
    if (enemy.overloadWarmupSeconds > 0.0F && enemy.overloadState == Enemy::OverloadState::WarmingUp) {
        enemy.overloadWarmupRemaining = std::max(0.0F, enemy.overloadWarmupRemaining - deltaSeconds);
        if (enemy.overloadWarmupRemaining <= 0.0F) {
            enemy.overloadState = Enemy::OverloadState::Active;
            PushCombatVisualEvent({td::CombatVfxKind::EnemyOverloadBurst, static_cast<td::EntityId>(enemy.id),
                                   td::kInvalidEntity, EnemyDisplayPosition(enemy), enemy.position,
                                   {0.0F, 1.0F, 0.0F}, 0.0F, 0.60F, 0, 0});
        }
    }

    // E5: charged execution.
    if (enemy.executeChargeSeconds <= 0.0F || enemy.executeDamage <= 0) {
        return;
    }
    if (enemy.silenced || !enemy.CanActivateAbility()) {
        InterruptExecute(enemy);
        return;
    }
    if (enemy.ActiveWaveTime(m_waveClock) < static_cast<double>(enemy.abilityActivationTime)) {
        return;
    }
    enemy.executeCooldownRemaining = std::max(0.0F, enemy.executeCooldownRemaining - deltaSeconds);

    if (enemy.executeTargetCell) {
        const auto tower = std::find_if(m_towers.begin(), m_towers.end(),
            [&enemy](const Tower& candidate) {
                return candidate.placement.cell == *enemy.executeTargetCell &&
                       candidate.combat.id == enemy.executeTargetId;
            });
        if (tower == m_towers.end()) {
            // Target died or was retreated: cancel and pay the normal cooldown.
            InterruptExecute(enemy);
            return;
        }
        // Leaving the original range does not break the charge, per design.
        enemy.executeChargeElapsed += deltaSeconds;
        if (enemy.executeChargeElapsed < enemy.executeChargeSeconds) {
            return;
        }
        const TileCoord cell = tower->placement.cell;
        const glm::vec3 towerPos = TowerBase(cell);
        PushCombatVisualEvent({td::CombatVfxKind::EnemyExecuteStrike, static_cast<td::EntityId>(enemy.id),
                               tower->combat.id, EnemyDisplayPosition(enemy), towerPos,
                               {0.0F, 1.0F, 0.0F}, 0.0F, 0.58F, 0, td::CombatVisualEvent::kCritical});
        tower->hitFlashRemaining = kHitFlashSeconds;
        tower->health = std::max(0, tower->health - enemy.executeDamage);
        const bool destroyed = tower->health == 0;
        enemy.executeTargetCell.reset();
        enemy.executeTargetId = 0;
        enemy.executeChargeElapsed = 0.0F;
        enemy.executeCooldownRemaining = enemy.executeCooldown;
        if (destroyed) {
            RemoveTowerAt(cell);
            SetTerrainNotice("Tower executed");
        }
        return;
    }

    if (enemy.executeCooldownRemaining > 0.0F) {
        return;
    }
    const float range = enemy.attackRange > 0.0F ? enemy.attackRange : 3.0F;
    const float rangeSquared = range * range;
    Tower* best = nullptr;
    for (Tower& tower : m_towers) {
        const glm::vec3 center = m_grid.CellCenter(tower.placement.cell);
        const glm::vec2 delta{center.x - enemy.position.x, center.z - enemy.position.z};
        if (glm::dot(delta, delta) > rangeSquared) {
            continue;
        }
        if (best == nullptr) {
            best = &tower;
        } else if (tower.taunting != best->taunting) {
            if (tower.taunting) best = &tower;
        } else if (tower.deployOrder > best->deployOrder) {
            best = &tower;
        }
    }
    if (best == nullptr) {
        return;
    }
    enemy.executeTargetCell = best->placement.cell;
    enemy.executeTargetId = best->combat.id;
    enemy.executeChargeElapsed = 0.0F;
}

bool Game::CleanseTowerBurn(TileCoord cell) {
    const auto found = std::find_if(m_towers.begin(), m_towers.end(),
        [cell](const Tower& tower) { return tower.placement.cell == cell; });
    if (found == m_towers.end()) {
        return false;
    }
    found->CleanseBurn();
    return true;
}

bool Game::SetTowerTaunt(TileCoord cell, bool taunting) {
    const auto found = std::find_if(m_towers.begin(), m_towers.end(),
        [cell](const Tower& tower) { return tower.placement.cell == cell; });
    if (found == m_towers.end()) {
        return false;
    }
    found->taunting = taunting;
    return true;
}

// ---------------------------------------------------------------------------
// Batch 3: spatial linkage (E7 breach hammer / E10 armoured carrier).
// ---------------------------------------------------------------------------
const Game::BreachableRock* Game::FindBreachableRock(TileCoord cell) const {
    if (!m_grid.Contains(cell)) return nullptr;
    const auto index = m_stoneIndex[CellIndex(cell)];
    return index < 0 ? nullptr : &m_breachableRocks[static_cast<std::size_t>(index)];
}

void Game::RebuildBreachRoutes() {
    m_breachRoutes.Rebuild(m_grid, Goals().data(), Goals().size(), m_boxes, &m_rocks,
                           std::nullopt, m_stoneIndex.data(), RoutePolicy::Breacher);
}

bool Game::TryBreachObstacle(Enemy& enemy, float deltaSeconds) {
    if (!enemy.canBreachObstacles || !enemy.movementTarget ||
        enemy.isFlying || enemy.IsAirdropping()) return false;
    const TileCoord target = *enemy.movementTarget;
    const auto box = std::find(m_boxes.begin(), m_boxes.end(), target);
    const bool stone = HasBreachableRock(target);
    if (!stone && box == m_boxes.end()) {
        enemy.breachProgress = 0.0F;
        return false;
    }
    if (!enemy.AttackReady(m_waveClock)) return true;
    enemy.breachProgress += deltaSeconds;
    if (enemy.breachProgress + 1e-6F < kEnemyMeleeInterval) return true;
    enemy.breachProgress = std::max(0.0F, enemy.breachProgress - kEnemyMeleeInterval);
    const auto index = CellIndex(target);
    const glm::vec3 targetCenter = m_grid.CellCenter(target);
    const glm::vec3 smashVec = targetCenter - enemy.position;
    const float smashLen2 = smashVec.x * smashVec.x + smashVec.z * smashVec.z;
    const glm::vec3 smashDir = smashLen2 > 1.0e-6F
        ? glm::vec3{smashVec.x, 0.0F, smashVec.z} * (1.0F / std::sqrt(smashLen2))
        : glm::vec3{0.0F, 0.0F, 1.0F};
    if (stone) {
        auto& rock = m_breachableRocks[static_cast<std::size_t>(m_stoneIndex[index])];
        rock.health = std::max(0, rock.health - std::max(1, EnemyAttack(enemy)));
        if (rock.health > 0) {
            const bool lowHp = rock.maxHealth > 0 && rock.health * 3 <= rock.maxHealth;
            PushCombatVisualEvent({td::CombatVfxKind::ObstacleHit, static_cast<td::EntityId>(enemy.id),
                                   td::kInvalidEntity, targetCenter, enemy.position, smashDir,
                                   0.0F, 0.38F, 1, lowHp ? td::CombatVisualEvent::kCritical : std::uint8_t{0}});
            return true;
        }
        m_stoneIndex[index] = -1;
        PushCombatVisualEvent({td::CombatVfxKind::ObstacleBreak, static_cast<td::EntityId>(enemy.id),
                               td::kInvalidEntity, targetCenter, enemy.position, smashDir,
                               0.0F, 0.72F, 1, td::CombatVisualEvent::kCritical});
    } else {
        m_boxes.erase(box);
        PushCombatVisualEvent({td::CombatVfxKind::ObstacleBreak, static_cast<td::EntityId>(enemy.id),
                               td::kInvalidEntity, targetCenter, enemy.position, smashDir,
                               0.0F, 0.62F, 2, 0});
    }
    m_obstacleDestroyed[index] = 1;
    enemy.breachProgress = 0.0F;
    enemy.movementTarget.reset();
    RefreshRouteFields();
    SetTerrainNotice(stone ? "Enemy hammer smashed a stone" : "Enemy hammer smashed a barricade");
    return true;
}

void Game::MeleeSplashTowers(const Enemy& enemy, TileCoord centerCell, int damage) {
    if (damage <= 0) {
        return;
    }
    // Pure 3D gate: the tile kind never matters, only the world-space height gap.
    const std::array<TileCoord, 4> neighbours{{
        {centerCell.x + 1, centerCell.z},
        {centerCell.x - 1, centerCell.z},
        {centerCell.x, centerCell.z + 1},
        {centerCell.x, centerCell.z - 1},
    }};
    m_splashDestroyed.clear();
    auto& destroyed = m_splashDestroyed;
    bool splashedAny = false;
    for (const TileCoord cell : neighbours) {
        auto tower = std::find_if(m_towers.begin(), m_towers.end(),
            [cell](const Tower& candidate) { return candidate.placement.cell == cell; });
        if (tower == m_towers.end()) {
            continue;
        }
        if (std::abs(TowerBase(cell).y - enemy.position.y) > enemy.meleeSplashMaxDeltaY) {
            continue;
        }
        splashedAny = true;
        tower->hitFlashRemaining = kHitFlashSeconds;
        tower->health = std::max(0, tower->health - damage);
        if (tower->health == 0) {
            CheckedPush(destroyed, cell);
        }
    }
    if (splashedAny) {
        PushCombatVisualEvent({td::CombatVfxKind::EnemyMeleeSplash, static_cast<td::EntityId>(enemy.id),
                               td::kInvalidEntity, m_grid.CellCenter(centerCell), enemy.position,
                               {0.0F, 1.0F, 0.0F}, 0.0F, 0.44F, 0, 0});
    }
    for (const auto cell : destroyed) {
        RemoveTowerAt(cell);
    }
}

std::optional<TileCoord> Game::FindCarrierDropCell(const Enemy& carrier) const {
    const auto origin = m_grid.WorldToCell(carrier.position);
    if (!origin) {
        return std::nullopt;
    }
    const auto legal = [this](TileCoord cell) {
        return m_grid.Contains(cell) && IsGroundWalkable(m_grid.At(cell).kind) &&
               !HasBox(cell) && !HasRock(cell) && !HasBreachableRock(cell) && FindPillar(cell) == nullptr;
    };
    if (legal(*origin)) {
        return origin;
    }
    const int width = m_grid.CellsX();
    std::array<bool, CombatCapacityPlan::gridLimit> visited{};
    std::array<TileCoord, CombatCapacityPlan::gridLimit> queue;
    std::size_t count = 0;
    queue.at(count++) = *origin;
    visited[static_cast<std::size_t>(origin->z) * width + origin->x] = true;
    for (std::size_t i = 0; i < count; ++i) {
        const TileCoord node = queue[i];
        for (const TileCoord step : {TileCoord{1, 0}, TileCoord{-1, 0}, TileCoord{0, 1}, TileCoord{0, -1}}) {
            const TileCoord next{node.x + step.x, node.z + step.z};
            if (!m_grid.Contains(next) || visited[static_cast<std::size_t>(next.z) * width + next.x]) {
                continue;
            }
            if (legal(next)) {
                return next;
            }
            visited[static_cast<std::size_t>(next.z) * width + next.x] = true;
            queue.at(count++) = next;
        }
    }
    return std::nullopt;
}

void Game::UpdateCarrierBoarding(Enemy& carrier) {
    if (carrier.carrierCapacity <= 0 || carrier.unloaded || carrier.health <= 0 ||
        carrier.inStasis) {
        return;
    }
    if (carrier.FreePassengerSlots() <= 0) {
        return;
    }
    const float radiusSquared = carrier.carrierPickupRadius * carrier.carrierPickupRadius;
    for (std::size_t i = 0; i < m_enemies.size(); ++i) {
        if (carrier.FreePassengerSlots() <= 0) {
            break;
        }
        Enemy& other = m_enemies[i];
        if (other.id == carrier.id || other.health <= 0 || !other.transportable) {
            continue;
        }
        if (other.forced || other.everTransported || other.inStasis || other.isFlying || other.IsAirdropping()) {
            continue;
        }
        if (other.blockedBy.has_value() || other.carrierCapacity != 0) {
            continue;
        }
        if (other.totemAura != TotemAuraKind::None) {
            continue;
        }
        const glm::vec2 offset{other.position.x - carrier.position.x,
                               other.position.z - carrier.position.z};
        if (glm::dot(offset, offset) > radiusSquared) {
            continue;
        }
        // Boarding invalidates a lock even if a carrier dies and unloads
        // before the next projectile update.
        m_projectiles.erase(std::remove_if(m_projectiles.begin(), m_projectiles.end(),
            [&](const Projectile& shot) { return shot.targetId == other.id; }), m_projectiles.end());
        other.stasisTransitionTick = LogicTick();
        other.inStasis = true;
        other.everTransported = true;
        other.carriedById = carrier.id;
        other.blockedBy.reset();
        carrier.passengers[static_cast<std::size_t>(carrier.passengerCount++)] = other.id;
    }
}

void Game::UnloadCarrierPassengers(Enemy& carrier) {
    if (carrier.unloaded) {
        return;
    }
    carrier.unloaded = true;
    if (carrier.passengerCount <= 0) {
        carrier.passengers = {};
        return;
    }
    const auto dropCell = FindCarrierDropCell(carrier);
    const int unloadedCount = carrier.passengerCount;
    const glm::vec3 dropPos = dropCell ? m_grid.CellCenter(*dropCell) : carrier.position;
    PushCombatVisualEvent({td::CombatVfxKind::EnemyCarrierUnload, static_cast<td::EntityId>(carrier.id),
                           td::kInvalidEntity, carrier.position, dropPos, {0.0F, 1.0F, 0.0F},
                           0.0F, 0.52F, static_cast<std::uint8_t>(std::clamp(unloadedCount, 1, 4)), 0});
    for (int i = 0; i < carrier.passengerCount; ++i) {
        const std::uint32_t pid = carrier.passengers[static_cast<std::size_t>(i)];
        auto found = std::find_if(m_enemies.begin(), m_enemies.end(),
            [pid](const Enemy& other) { return other.id == pid; });
        if (found == m_enemies.end() || found->health <= 0) {
            continue;
        }
        found->accumulatedStasisTicks += LogicTick() - found->stasisTransitionTick;
        found->stasisTransitionTick = LogicTick();
        found->inStasis = false;
        found->carriedById = 0;
        if (dropCell) {
            found->position = m_grid.CellCenter(*dropCell);
            found->movementTarget = NextEnemyStep(*found, *dropCell, false);
        }
        // Bumping the generation resets prevWorldMatrix, so TAA stays clean when a
        // passenger reappears after a cross-portal ride.
        ++found->teleportGeneration;
    }
    carrier.passengerCount = 0;
    carrier.passengers = {};
}

void Game::KillCarrierPassengers(Enemy& carrier, DamageCause cause) {
    if (carrier.passengerCount <= 0) {
        return;
    }
    for (int i = 0; i < carrier.passengerCount; ++i) {
        const std::uint32_t pid = carrier.passengers[static_cast<std::size_t>(i)];
        auto found = std::find_if(m_enemies.begin(), m_enemies.end(),
            [pid](const Enemy& other) { return other.id == pid; });
        if (found == m_enemies.end()) {
            continue;
        }
        found->health = 0;
        found->remainingHits = 0;
        found->inStasis = false;
        found->carriedById = 0;
        found->lastDeathCause = cause;
        found->lastDamageOwnerId = found->killingOwnerId = carrier.killingOwnerId;
    }
    carrier.passengerCount = 0;
    carrier.passengers = {};
}

void Game::RecordDeath(const Enemy& enemy) {
    CheckedPush(m_deaths, {enemy.id, m_levelGeneration, enemy.killingOwnerId,
                           enemy.HasBounty() ? enemy.bountyOwnerId : 0, enemy.lastDeathCause});
}

void Game::Launch(const Tower& tower, Projectile shot, bool skillShot) {
    shot.damageOwnerId = tower.combat.id;
    shot.targetGeneration = m_levelGeneration;
    shot.originPos = TowerBase(tower.placement.cell);
    shot.ruleset = tower.m1Combat ? TowerRuleset::Classes8 : TowerRuleset::Legacy5;
    shot.skillShot = skillShot || tower.combat.skillActive;
    if (tower.m1Combat) {
        shot.attackMode = td::EffectiveTowerMode(tower.cls,
            shot.skillShot ? tower.combat.activeSkillMode : tower.combat.mode);
    }
    if (shot.source.preset == TowerPreset::Fan) shot.splashRadius = kSplashRadius;
    if (shot.source.preset == TowerPreset::Slow) shot.slowSeconds = kSlowSeconds;
    CheckedPush(m_projectiles, shot);
}

void Game::MoveProjectiles(float deltaSeconds) {
    const float step = kProjectileSpeed * deltaSeconds;
    for (auto shot = m_projectiles.begin(); shot != m_projectiles.end();) {
        auto enemy = m_enemies.end();
        std::optional<glm::vec3> aim;
        if (shot->targetGeneration != m_levelGeneration) {
            shot = m_projectiles.erase(shot);
            continue;
        }
        if (shot->pillar) {
            const auto* pillar = FindPillar(*shot->pillar);
            if (pillar && !pillar->fallStep) {
                aim = m_grid.CellCenter(pillar->cell) + glm::vec3{0.0F, 0.72F, 0.0F};
            }
        } else {
            const auto id = shot->targetId;
            enemy = std::find_if(m_enemies.begin(), m_enemies.end(),
                [id](const Enemy& target) { return target.id == id; });
            // M1/M2/M3 的塔按各自射程自行选目标，不受旧 5 预设的固定图案约束
            if (enemy != m_enemies.end() && enemy->health > 0 && !enemy->inStasis &&
                (shot->ruleset == TowerRuleset::Classes8 ||
                 (enemy->blockedBy == shot->source.cell && enemy->blockedById == shot->damageOwnerId) ||
                 CoversEnemy(shot->source, *enemy))) {
                aim = EnemyDisplayPosition(*enemy) + glm::vec3{0.0F, kEnemyCenterHeight, 0.0F};
            }
        }
        if (!aim) {
            shot = m_projectiles.erase(shot);
            continue;
        }

        const glm::vec3 offset = *aim - shot->position;
        const float distance = glm::length(offset);
        if (distance <= step) {
            if (shot->pillar) {
                HitPillar(*shot->pillar, *shot);
            } else {
                // Batch 2: shots settle through DamageEvent so E11 deflect can use the
                // true 3D muzzle distance. Splash still damages stealthed enemies.
                const auto hitEnemy = [&](Enemy& target, int damage) {
                    ApplyDamage(target.id,
                                DamageEvent{shot->damageOwnerId, shot->originPos, static_cast<float>(damage),
                                            shot->damageType, DamageCause::DirectAttack, true,
                                            shot->armorIgnoreRatio});
                    // M3: 扇射超载对低重量敌人的命中顿挫
                    if (shot->onHitStunSec > 0.0F && !target.isBossOrUnstoppable) {
                        target.stunnedRemaining = std::max(target.stunnedRemaining, shot->onHitStunSec);
                    }
                };
                hitEnemy(*enemy, shot->damage);
                if (shot->splashRadius > 0.0F) {
                    for (auto& target : m_enemies) {
                        const glm::vec3 delta = target.position - enemy->position;
                        if (&target != &*enemy && target.health > 0 && !target.inStasis &&
                            glm::dot(delta, delta) <= shot->splashRadius * shot->splashRadius) {
                            hitEnemy(target, std::max(1, shot->damage / 2));
                        }
                    }
                } else if (shot->slowSeconds > 0.0F) {
                    enemy->slowedRemaining = shot->slowSeconds;
                }
            }
            shot = m_projectiles.erase(shot);
        } else {
            if (++shot->lifetimeTicks >= kMaxProjectileLifetimeTicks) {
                ++m_projectileTimeouts;
                shot = m_projectiles.erase(shot);
                continue;
            }
            shot->position += offset * (step / distance);
            ++shot;
        }
    }

    for (Enemy& enemy : m_enemies) {
        if (enemy.health == 0) {
            RecordDeath(enemy);
            const std::uint8_t deathStyle = enemy.lastDeathCause == DamageCause::VoidKill ? 2 : (enemy.IsFrozen() ? 1 : 0);
            PushCombatVisualEvent({td::CombatVfxKind::EnemyDeath, static_cast<td::EntityId>(enemy.id),
                                   enemy.killingOwnerId, EnemyDisplayPosition(enemy), enemy.position,
                                   enemy.colorTint, 0.0F, deathStyle == 2 ? 0.62F : 0.55F, deathStyle,
                                   enemy.isBossOrUnstoppable ? td::CombatVisualEvent::kCritical : std::uint8_t{0}});
            AwardTowerBounty(enemy);
            QueueDeathBurst(enemy);
        }
    }
    const auto killed = std::remove_if(m_enemies.begin(), m_enemies.end(),
        [](const Enemy& enemy) { return enemy.health == 0; });
    m_kills += static_cast<int>(m_enemies.end() - killed);
    m_enemies.erase(killed, m_enemies.end());
}

void Game::FireTowers(float deltaSeconds) {
    for (Tower& tower : m_towers) {
        if (!CanTowerAct(tower)) {
            continue;
        }
        const bool submerged = IsTowerSubmerged(tower);
        if (!submerged) {
            TryTowerDisplacement(tower, deltaSeconds);
        }
        const float shotTime = deltaSeconds * (submerged ? kSubmergedFireRate : 1.0F);
        tower.cooldown = std::max(0.0F, tower.cooldown - shotTime);
        if (tower.cooldown > 0.0F) {
            continue;
        }

        const float interval = kShotInterval *
            (TowerFloor(tower) == TileEffect::Haste ? kHasteShotInterval : 1.0F);
        const auto& placement = tower.placement;
        const glm::vec3 lift = TowerBase(placement.cell) - m_grid.CellCenter(placement.cell);
        const glm::vec3 muzzle = BarrelTip(placement, m_grid) + lift;
        const auto pillar = std::find_if(m_pillars.begin(), m_pillars.end(),
            [&](const Pillar& candidate) {
                return !candidate.collapsed && !candidate.fallStep && CoversCell(placement, candidate.cell);
            });
        if (pillar != m_pillars.end()) {
            Launch(tower, {muzzle, 0, placement, TowerAttack(tower), pillar->cell,
                                     TowerBase(placement.cell)});
            tower.cooldown = interval;
            continue;
        }

        const glm::vec3 center = TowerBase(placement.cell);
        const Enemy* target = nullptr;
        float closest = std::numeric_limits<float>::infinity();
        for (const Enemy& enemy : m_enemies) {
            // E4: stealthed enemies cannot be acquired, but still eat splash damage.
            // Batch 3: cargo held in Stasis is out of reach for target acquisition.
            if (enemy.IsStealthed() || enemy.inStasis) {
                continue;
            }
            if (enemy.forced || (enemy.blockedBy != tower.placement.cell &&
                                 !CoversEnemy(tower.placement, enemy))) {
                continue;
            }
            const glm::vec2 offset{enemy.position.x - center.x, enemy.position.z - center.z};
            const float distanceSquared = glm::dot(offset, offset);
            if (distanceSquared < closest) {
                closest = distanceSquared;
                target = &enemy;
            }
        }
        if (target) {
            Launch(tower, {muzzle, target->id, placement, TowerAttack(tower), std::nullopt,
                                     center});
            tower.cooldown = interval;
        }
    }
}

bool Game::CoversEnemy(const TowerPlacement& tower, const Enemy& enemy) const {
    if ((enemy.isFlying || enemy.IsAirdropping()) && !StatsOf(tower.preset).canTargetAir) {
        return false;
    }
    const auto cell = m_grid.WorldToCell(enemy.position);
    return cell && CoversCell(tower, *cell);
}

std::uint32_t Game::NextGeneration() {
    if (m_generation == std::numeric_limits<std::uint32_t>::max())
        throw std::overflow_error("combat generation exhausted");
    return ++m_generation;
}

td::TowerInstanceId Game::NewTowerId(TileCoord cell) {
    const auto slot = static_cast<std::uint32_t>(cell.z * m_grid.CellsX() + cell.x + 1);
    return td::TowerHandle(NextGeneration(), slot);
}

void Game::Reset() {
    m_bossTemplate = -1;
    if (m_levelConfig.id == LevelId::Builtin && m_levelConfig.customId == kBossChallengeId &&
        !Templates().empty() && Templates().back().tier == EnemyTier::Boss)
        m_bossTemplate = static_cast<int>(Templates().size() - 1);
    m_boss = {};
    m_levelGeneration = NextGeneration();
    m_deaths.clear();
    m_towers.clear();
    m_boxes.clear();
    m_pads.clear();
    m_rocks.clear();
    std::fill(m_obstacleDestroyed.begin(), m_obstacleDestroyed.end(), 0);
    std::fill(m_stoneIndex.begin(), m_stoneIndex.end(), -1);
    m_breachableRocks.clear();
    for (const auto& rock : m_levelConfig.breachableRocks) {
        m_stoneIndex[CellIndex(rock.cell)] = static_cast<std::int16_t>(m_breachableRocks.size());
        CheckedPush(m_breachableRocks, {rock.cell, rock.maxHp, rock.maxHp});
    }
    m_pillars.clear();
    for (std::size_t i = 0; i < m_levelConfig.pillarCells.size(); ++i) {
        Pillar pillar{m_levelConfig.pillarCells[i]};
        pillar.yawDegrees = m_levelConfig.PillarYawAt(i);
        CheckedPush(m_pillars, pillar);
    }
    m_enemies.clear();
    m_pendingBursts.clear();
    m_crushed.clear();
    m_destroyed.clear();
    m_burntOut.clear();
    m_splashDestroyed.clear();
    m_pendingSplits.clear();
    m_fallingEnemies.clear();
    m_projectiles.clear();
    m_nextArrowVisualId = 0;
    m_phase = Phase::Build;
    m_wave = {};
    m_waveClock = 0.0;
    m_startedWaves = m_nextWave = m_defaultSpawnRoundRobin = 0;
    m_projectileTimeouts = m_visualEventOverwrites = 0;
    for (auto& wave : m_waveRuntimes) {
        wave.started = false;
        wave.startedAt = 0.0;
        wave.cursor = 0;
        wave.live = wave.keySpawned = wave.keyAlive = 0;
        wave.clearedAt = wave.conditionAt = -1.0;
    }
    m_nextEnemyId = 1;
    m_nextDeployOrder = 0;
    // The F2 health boost only lasts for the current battle.
    m_maxBaseHealth = std::clamp(m_levelConfig.initialBaseHp, 1, 999);
    m_baseHealth = m_maxBaseHealth;
    m_kills = 0;
    m_cost = m_operatorProfile == td::OperatorProfile::Battle ? kInitialCost : m_initialCost;
    m_costProgress = 0.0;
    m_redeploy.fill(0.0F);
    m_redeployM1.fill(0.0F);
    m_redeployReducedM1.fill(0.0F);
    m_goldenTiles.clear();
    m_stampedes.clear();
    std::fill(m_steedGroups.begin(), m_steedGroups.end(), StampedeGroup{});
    std::fill(m_steedHits.begin(), m_steedHits.end(), 0);
    m_nextStampedeId = 1;
    m_combatVisualEvents.fill({});
    m_nextCombatVisualEvent = 0;
    m_vanguardCostPulseSeq = 0;
    m_vanguardCostPulseSimTime = -10.0F;
    m_snowSkillWeight = 0.0F;
    m_paused = false;
    m_demoLightening = false;
    m_speed = 1;
    m_timeAccumulator = 0.0;
    m_logicTick = 0;
    m_terrainNotice = nullptr;
    m_terrainNoticeTime = 0.0F;
    m_environment.Reset();
    m_environment.Force(m_levelConfig.defaultAtmosphere.environment);
    if (m_levelConfig.defaultAtmosphere.tideLevel &&
        m_environment.State() == EnvironmentState::Tide) {
        m_environment.SetTideLevel(*m_levelConfig.defaultAtmosphere.tideLevel);
    }
    ResetResonance();
    RefreshRouteFields();
}
