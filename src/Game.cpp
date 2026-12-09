#include "Game.h"
#include "LevelMap.h"

#include <algorithm>
#include <cmath>
#include <limits>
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
    : m_levelConfig(GetLevelConfig(level)),
      m_grid(CreateLevelMap(level)),
      m_environment(m_grid, m_levelConfig.entryCell),
      m_routes(m_grid, m_levelConfig.EffectiveGoals(), m_boxes, std::nullopt, m_levelConfig.portals),
      m_baseHealth(std::clamp(m_levelConfig.initialBaseHp, 1, 999)),
      m_maxBaseHealth(std::clamp(m_levelConfig.initialBaseHp, 1, 999)),
      m_initialCost(std::clamp(initialCost, 0, kMaxCost)),
      m_ctorCostOverride(initialCost != kInitialCost),
      m_cost(m_initialCost) {
    for (std::size_t i = 0; i < m_levelConfig.pillarCells.size(); ++i) {
        Pillar pillar{m_levelConfig.pillarCells[i]};
        pillar.yawDegrees = m_levelConfig.PillarYawAt(i);
        m_pillars.push_back(pillar);
    }
    RebuildCustomSchedule();
    ResetResonance();
}

bool Game::IsGoalCell(TileCoord cell) const {
    const auto goals = Goals();
    return std::find(goals.begin(), goals.end(), cell) != goals.end();
}

float Game::FlyingCruiseHeight(float worldX, float worldZ) const {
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
    return maxH + 0.95F;
}

void Game::RebuildCustomSchedule() {
    m_effectiveWaves = BuildEffectiveWaves(m_levelConfig);
    m_waveRuntimes.clear();
    m_waveClock = 0.0;
    m_startedWaves = 0;
    m_nextWave = 0;
    m_defaultSpawnRoundRobin = 0;
    m_waveRuntimes.resize(m_effectiveWaves.size());
    for (std::size_t wi = 0; wi < m_effectiveWaves.size(); ++wi) {
        auto& runtime = m_waveRuntimes[wi];
        runtime.schedule.reserve(static_cast<std::size_t>(m_effectiveWaves[wi].EnemyCount()));
        for (const auto& group : m_effectiveWaves[wi].groups) {
            const int count = std::max(1, group.count);
            const float interval = std::max(0.05F, group.intervalSeconds);
            const float startTime = std::max(0.0F, group.offsetSeconds);
            for (int i = 0; i < count; ++i) {
                runtime.schedule.push_back(ScheduledSpawn{
                    startTime + interval * static_cast<float>(i),
                    group.spawnType,
                    group.spawnIndex,
                    group.dropCell,
                    group.enemyTemplateId,
                    group.pathMode,
                    group.targetGoalIndex,
                    group.waypoints,
                    group.isKeyTarget});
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
            const ScheduledSpawn item = runtime.schedule[runtime.cursor++];
            if (item.isKeyTarget) ++runtime.keySpawned;
            SpawnScheduledEnemy(item, static_cast<int>(wi));
        }
    }
}

void Game::RefreshWaveLiveCounts() {
    for (auto& runtime : m_waveRuntimes) {
        runtime.live = 0;
        runtime.keyAlive = 0;
    }
    for (const auto& enemy : m_enemies) {
        if (enemy.health <= 0 || enemy.waveIndex < 0 ||
            enemy.waveIndex >= static_cast<int>(m_waveRuntimes.size())) {
            continue;
        }
        auto& runtime = m_waveRuntimes[static_cast<std::size_t>(enemy.waveIndex)];
        ++runtime.live;
        if (enemy.isKeyTarget) ++runtime.keyAlive;
    }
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
    if (!UsesCustomSpawns()) {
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
    const auto goals = Goals();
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
    if (enemy.pathMode == SpawnPathMode::Waypoints) {
        while (enemy.nextWaypointIndex < enemy.waypoints.size()) {
            const auto& wp = enemy.waypoints[enemy.nextWaypointIndex];
            if (fromCell == wp.cell) {
                if (allowWaitStart && wp.waitSeconds > 0.0F) {
                    enemy.waypointWaitRemaining = wp.waitSeconds;
                }
                ++enemy.nextWaypointIndex;
                continue;
            }
            const RouteField wpRoutes = BuildRoutesTo({wp.cell}, m_boxes, m_rocks);
            if (const auto next = NextEnemyCell(fromCell, wpRoutes)) {
                return next;
            }
            // Waypoint unreachable (e.g., blocked by a box or placed off-route) -> skip and fall back.
            ++enemy.nextWaypointIndex;
        }
    }

    const auto goals = Goals();
    if (enemy.targetGoalIndex >= 0 && enemy.targetGoalIndex < static_cast<int>(goals.size())) {
        const TileCoord targetGoal = goals[static_cast<std::size_t>(enemy.targetGoalIndex)];
        if (fromCell == targetGoal) {
            return std::nullopt;
        }
        const RouteField goalRoutes = BuildRoutesTo({targetGoal}, m_boxes, m_rocks);
        if (const auto next = NextEnemyCell(fromCell, goalRoutes)) {
            return next;
        }
    }
    if (IsGoalCell(fromCell)) {
        return std::nullopt;
    }
    return NextEnemyCell(fromCell, m_routes);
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
    SetLevel({GetLevelConfig(id), CreateLevelMap(id)});
}

void Game::SetLevel(LevelData level) {
    m_levelConfig = std::move(level.config);
    m_grid = std::move(level.grid);
    m_maxBaseHealth = std::clamp(m_levelConfig.initialBaseHp, 1, 999);
    if (!m_ctorCostOverride) {
        m_initialCost = std::clamp(m_levelConfig.initialCost, 0, kMaxCost);
    }
    const auto spawns = m_levelConfig.EffectiveGroundSpawns();
    TileCoord lightSeed = kInvalidCell;
    if (!spawns.empty() && m_grid.Contains(spawns.front())) lightSeed = spawns.front();
    else if (!m_levelConfig.airSpawns.empty() && m_grid.Contains(m_levelConfig.airSpawns.front())) {
        lightSeed = m_levelConfig.airSpawns.front();
    }
    m_environment.Reconfigure(m_grid, lightSeed);
    Reset();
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
        m_towers.push_back({placement});
        auto& tower = m_towers.back();
        tower.onPad = HasPad(placement.cell);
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
    RemoveTowerAt(cell);
    m_cost = std::min(kMaxCost, m_cost + RetreatRefund(preset));
    if (m_cost == kMaxCost) {
        m_costProgress = 0.0;
    }
    m_redeploy[PresetIndex(preset)] = kRedeploySeconds;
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
    m_projectiles.erase(std::remove_if(m_projectiles.begin(), m_projectiles.end(),
        [cell](const Projectile& shot) { return shot.source.cell == cell; }), m_projectiles.end());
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

Game::Placement Game::EvaluateBoxPlacement(TileCoord cell, std::optional<RouteField>& candidate) const {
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

    candidate.emplace(BuildRoutes(m_boxes, m_rocks, cell));
    return RoutesAreSafe(*candidate, cell) ? Placement::Allowed : Placement::RouteBlocked;
}

Game::Placement Game::CheckBoxPlacement(TileCoord cell) const {
    std::optional<RouteField> candidate;
    return EvaluateBoxPlacement(cell, candidate);
}

Game::Placement Game::PlaceBox(TileCoord cell) {
    std::optional<RouteField> candidate;
    const auto result = EvaluateBoxPlacement(cell, candidate);
    if (result == Placement::Allowed) {
        m_boxes.push_back(cell);
        ApplyRoutes(std::move(*candidate));
    }
    return result;
}

bool Game::RetreatBox(TileCoord cell) {
    if (m_phase == Phase::Victory || m_phase == Phase::Defeat || !HasBox(cell)) {
        return false;
    }
    auto remaining = m_boxes;
    remaining.erase(std::find(remaining.begin(), remaining.end(), cell));
    auto routes = BuildRoutes(remaining, m_rocks);
    m_boxes = std::move(remaining);
    ApplyRoutes(std::move(routes));
    return true;
}

void Game::ApplyRoutes(RouteField routes) {
    m_routes = std::move(routes);
    for (auto& enemy : m_enemies) {
        if (enemy.isFlying || enemy.IsAirdropping()) {
            continue;
        }
        const auto cell = m_grid.WorldToCell(enemy.position);
        if (!enemy.forced && cell && enemy.movementTarget != cell &&
            enemy.movementTarget != NextEnemyStep(enemy, *cell, false)) {
            // Turn at the center of the occupied cell to avoid cutting a blocked corner.
            enemy.movementTarget = cell;
        }
    }
}

void Game::StartWave() {
    if (!m_paused && (m_phase == Phase::Build || m_phase == Phase::Intermission)) {
        m_wave.Begin();
        m_environment.BeginWave();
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

void Game::ResumeEnvironmentSchedule() {
    m_environment.ResumeAutomatic();
    ResolvePads();
    RefreshBlocks();
    for (Tower& tower : m_towers) {
        tower.effects.stormTickProgress = 0.0;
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
    for (int step = 0; step < m_speed; ++step) {
        Advance(deltaSeconds);
    }
}

void Game::Advance(float deltaSeconds) {
    m_terrainNoticeTime = std::max(0.0F, m_terrainNoticeTime - deltaSeconds);
    const auto decayFlash = [deltaSeconds](auto& entities) {
        for (auto& entity : entities) {
            entity.hitFlashRemaining = std::max(0.0F, entity.hitFlashRemaining - deltaSeconds);
        }
    };
    decayFlash(m_enemies);
    decayFlash(m_towers);
    decayFlash(m_pillars);
    m_environment.Update(deltaSeconds, m_phase == Phase::Wave);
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
        if (m_phase == Phase::Intermission && m_wave.TickBuild(deltaSeconds)) {
            StartWave();
        }
        return;
    }

    UpdatePillars(deltaSeconds);
    SpawnEnemies(deltaSeconds);
    MoveProjectiles(deltaSeconds);
    MoveEnemies(deltaSeconds);
    SpawnDeathBursts();
    if (m_baseHealth == 0) {
        m_phase = Phase::Defeat;
        m_projectiles.clear();
    } else if (PendingSpawns() == 0 && m_enemies.empty()) {
        if (UsesCustomSpawns()) {
            m_phase = (m_nextWave >= m_waveRuntimes.size()) ? Phase::Victory : Phase::Wave;
        } else {
            m_phase = m_wave.PrepareNext() ? Phase::Intermission : Phase::Victory;
        }
        m_projectiles.clear();
    } else {
        FireTowers(deltaSeconds);
    }
}

void Game::UpdateEconomy(float deltaSeconds) {
    if (m_phase == Phase::Victory || m_phase == Phase::Defeat) {
        return;
    }
    for (float& cooldown : m_redeploy) {
        cooldown = std::max(0.0F, cooldown - deltaSeconds);
    }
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
    for (Tower& tower : m_towers) {
        auto& effects = tower.effects;
        effects.frozenRemaining = std::max(0.0F, effects.frozenRemaining - deltaSeconds);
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
}

void Game::SpawnEnemies(float deltaSeconds) {
    if (!UsesCustomSpawns()) {
        m_wave.TickSpawns(deltaSeconds);
        const auto groundSpawns = GroundSpawns();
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
                enemy.movementTarget = m_routes.Next(spawnCell);
            }
            m_enemies.push_back(std::move(enemy));
        }
        return;
    }

    UpdateStructuredWaves(deltaSeconds);
}

void Game::SpawnScheduledEnemy(const ScheduledSpawn& item, int waveIndex) {
    const auto groundSpawns = GroundSpawns();
    const auto& airSpawns = AirSpawns();
    const auto defaultTemplates = DefaultEnemyTemplates();
    const auto& templates = m_levelConfig.enemyTemplates.empty()
        ? defaultTemplates : m_levelConfig.enemyTemplates;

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
        enemy.archetype = EnemyArchetype::Regular;
        enemy.customMaxHp = std::max(1, tpl.maxHp);
        enemy.health = enemy.customMaxHp;
        enemy.customSpeed = std::clamp(tpl.moveSpeed, 0.25F, 8.0F);
        enemy.customAttack = std::max(1, tpl.attackDamage);
        enemy.customGoalDamage = std::max(1, tpl.goalDamage);
        enemy.baseWeight = std::clamp(tpl.baseWeight, 1, 3);
        enemy.pitImmune = tpl.pitImmune || flying;
        enemy.visualScale = std::clamp(tpl.scale, 0.5F, 2.0F);
        enemy.colorTint = tpl.colorTint;
        enemy.customVisual = tpl.visualVariant;
        enemy.customName = tpl.name;
        enemy.isFlying = flying;
        enemy.pathMode = item.pathMode;
        enemy.targetGoalIndex = item.targetGoalIndex;
        enemy.waypoints = item.waypoints;
        enemy.nextWaypointIndex = 0;
        enemy.waypointWaitRemaining = 0.0F;
        enemy.waveIndex = waveIndex;
        enemy.isKeyTarget = item.isKeyTarget;

        const auto goals = Goals();
        if (enemy.targetGoalIndex >= 0 && enemy.targetGoalIndex < static_cast<int>(goals.size())) {
            enemy.activeGoalCell = goals[static_cast<std::size_t>(enemy.targetGoalIndex)];
        }

        if (isAirdrop) {
            const glm::vec3 groundCenter = m_grid.CellCenter(spawnCell);
            enemy.airdropCell = spawnCell;
            enemy.airdropGroundY = flying ? FlyingCruiseHeight(groundCenter.x, groundCenter.z) : groundCenter.y;
            enemy.airdropRemaining = kAirdropSeconds;
            enemy.position = {groundCenter.x, enemy.airdropGroundY + kAirdropDropHeight, groundCenter.z};
            enemy.movementTarget.reset();
        } else if (enemy.isFlying) {
            enemy.position.y = FlyingCruiseHeight(enemy.position.x, enemy.position.z);
            if (enemy.pathMode == SpawnPathMode::Waypoints && !enemy.waypoints.empty()) {
                enemy.movementTarget = enemy.waypoints.front().cell;
            } else {
                enemy.movementTarget = ResolveFlyingGoalCell(enemy, spawnCell);
            }
        } else {
            if (enemy.pathMode == SpawnPathMode::Waypoints && !enemy.waypoints.empty() &&
                enemy.waypoints.front().cell == spawnCell) {
                enemy.movementTarget = spawnCell;
            } else {
                enemy.movementTarget = NextEnemyStep(enemy, spawnCell, false);
            }
        }
        m_enemies.push_back(std::move(enemy));
    }
}

void Game::QueueDeathBurst(const Enemy& enemy) {
    if (enemy.customMaxHp == 0 && enemy.archetype == EnemyArchetype::Armored) {
        m_pendingBursts.push_back(enemy.position);
        m_pendingBurstWaves.push_back(enemy.waveIndex);
    }
}

void Game::SpawnDeathBursts() {
    for (std::size_t bi = 0; bi < m_pendingBursts.size(); ++bi) {
        const glm::vec3& origin = m_pendingBursts[bi];
        const int waveIndex = bi < m_pendingBurstWaves.size() ? m_pendingBurstWaves[bi] : -1;
        const auto originCell = m_grid.WorldToCell(origin);
        const auto target = originCell ? NextEnemyCell(*originCell, m_routes) : std::nullopt;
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
            m_enemies.push_back(lamb);
        }
    }
    m_pendingBursts.clear();
    m_pendingBurstWaves.clear();
}

void Game::MoveEnemies(float deltaSeconds) {
    int breachDamage = 0;
    for (Enemy& enemy : m_enemies) {
        enemy.blockedFeedback = std::max(0.0F, enemy.blockedFeedback - deltaSeconds);
        if (enemy.spawnBurstElapsed < kEnemySpawnBurstSeconds) {
            enemy.spawnBurstElapsed = std::min(kEnemySpawnBurstSeconds,
                                               enemy.spawnBurstElapsed + deltaSeconds);
            continue;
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
            const glm::vec3 landedCenter = m_grid.CellCenter(enemy.airdropCell);
            enemy.position = {landedCenter.x, enemy.airdropGroundY, landedCenter.z};
            if (enemy.isFlying) {
                if (enemy.pathMode == SpawnPathMode::Waypoints && !enemy.waypoints.empty()) {
                    enemy.movementTarget = enemy.waypoints.front().cell;
                } else {
                    enemy.movementTarget = ResolveFlyingGoalCell(enemy, enemy.airdropCell);
                }
            } else {
                if (enemy.pathMode == SpawnPathMode::Waypoints && !enemy.waypoints.empty() &&
                    enemy.waypoints.front().cell == enemy.airdropCell) {
                    enemy.movementTarget = enemy.airdropCell;
                } else {
                    enemy.movementTarget = NextEnemyStep(enemy, enemy.airdropCell, false);
                }
                if (const auto* tower = FindTower(enemy.airdropCell)) {
                    TryAssignBlock(enemy, *tower);
                }
            }
        }
        const bool slowed = enemy.slowedRemaining > 0.0F;
        enemy.slowedRemaining = std::max(0.0F, enemy.slowedRemaining - deltaSeconds);
        const float baseSpeed = enemy.customSpeed > 0.0F
            ? enemy.customSpeed : EnemyStatsOf(enemy.archetype).speed;

        if (enemy.isFlying) {
            float remaining = moveDelta;
            while (remaining > 0.0F && enemy.health > 0 && (enemy.movementTarget || enemy.waypointWaitRemaining > 0.0F)) {
                if (enemy.waypointWaitRemaining > 0.0F) {
                    const float waited = std::min(remaining, enemy.waypointWaitRemaining);
                    enemy.waypointWaitRemaining -= waited;
                    remaining -= waited;
                    const float targetY = FlyingCruiseHeight(enemy.position.x, enemy.position.z);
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
                    if (enemy.pathMode == SpawnPathMode::Waypoints &&
                        enemy.nextWaypointIndex < enemy.waypoints.size() &&
                        enemy.waypoints[enemy.nextWaypointIndex].cell == target) {
                        enemy.waypointWaitRemaining = std::max(0.0F, enemy.waypoints[enemy.nextWaypointIndex].waitSeconds);
                        ++enemy.nextWaypointIndex;
                        if (enemy.nextWaypointIndex < enemy.waypoints.size()) {
                            enemy.movementTarget = enemy.waypoints[enemy.nextWaypointIndex].cell;
                        } else {
                            enemy.movementTarget = ResolveFlyingGoalCell(enemy, target);
                        }
                    } else {
                        enemy.movementTarget.reset();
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
                const float targetY = FlyingCruiseHeight(enemy.position.x, enemy.position.z);
                enemy.position.y += (targetY - enemy.position.y) * std::min(1.0F, spent * 8.0F);
                if (distance - step <= epsilon) {
                    arriveFlying();
                }
            }
        } else {
            float remaining = enemy.forced ? AdvanceForcedMotion(enemy, moveDelta) : moveDelta;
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
                const TileCoord target = *enemy.movementTarget;
                const glm::vec3 center = m_grid.CellCenter(target);
                const glm::vec3 offset = center - enemy.position;
                const float distance = glm::length(offset);
                constexpr float epsilon = 0.00005F;
                auto arriveAtTarget = [&]() {
                    if (const auto* portal = FindPortalEntry(target)) {
                        enemy.blockedBy.reset();
                        enemy.position = m_grid.CellCenter(portal->exitCell);
                        ++enemy.teleportGeneration;
                        enemy.movementTarget = NextEnemyStep(enemy, portal->exitCell, true);
                    } else {
                        enemy.position = center;
                        enemy.movementTarget = NextEnemyStep(enemy, target, true);
                    }
                };
                if (distance <= epsilon) {
                    arriveAtTarget();
                    continue;
                }
                const glm::vec3 direction = offset / distance;
                // Sample just ahead so crossing a boundary changes effects in either direction.
                const auto cell = enemy.blockedBy.value_or(
                    m_grid.WorldToCell(enemy.position + direction * epsilon).value_or(target));
                if (AdvanceBlocking(enemy, cell, remaining)) {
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
        }

        const auto curCell = m_grid.WorldToCell(enemy.position);
        const bool reachedGoal = !enemy.IsAirdropping() && !enemy.movementTarget &&
                                 enemy.waypointWaitRemaining <= 0.0F &&
                                 curCell && IsGoalCell(*curCell);
        if (enemy.health == 0) {
            ++m_kills;
            QueueDeathBurst(enemy);
        } else if (reachedGoal) {
            breachDamage += (enemy.customGoalDamage > 0 ? enemy.customGoalDamage : EnemyAttack(enemy));
        }
    }

    const auto removed = std::remove_if(m_enemies.begin(), m_enemies.end(),
        [this](const Enemy& enemy) {
            const auto curCell = m_grid.WorldToCell(enemy.position);
            return enemy.health == 0 ||
                   (!enemy.IsAirdropping() && !enemy.movementTarget &&
                    enemy.waypointWaitRemaining <= 0.0F &&
                    curCell && IsGoalCell(*curCell));
        });
    m_baseHealth = std::max(0, m_baseHealth - breachDamage);
    m_enemies.erase(removed, m_enemies.end());
}

void Game::DamageEnemy(Enemy& enemy, int damage) {
    const int armor = enemy.customMaxHp > 0 ? 0 : EnemyStatsOf(enemy.archetype).armor;
    enemy.health = std::max(0, enemy.health - std::max(1, damage - armor));
    enemy.hitFlashRemaining = kHitFlashSeconds;
}

bool Game::ApplyDamage(std::uint32_t id, int damage) {
    const auto found = std::find_if(m_enemies.begin(), m_enemies.end(),
        [id](const Enemy& enemy) { return enemy.id == id && enemy.health > 0; });
    if (found == m_enemies.end()) {
        return false;
    }
    DamageEnemy(*found, damage);
    return true;
}

void Game::MoveProjectiles(float deltaSeconds) {
    const float step = kProjectileSpeed * deltaSeconds;
    for (auto shot = m_projectiles.begin(); shot != m_projectiles.end();) {
        auto enemy = m_enemies.end();
        std::optional<glm::vec3> aim;
        if (shot->pillar) {
            const auto* pillar = FindPillar(*shot->pillar);
            if (pillar && !pillar->fallStep) {
                aim = m_grid.CellCenter(pillar->cell) + glm::vec3{0.0F, 0.72F, 0.0F};
            }
        } else {
            const auto id = shot->targetId;
            enemy = std::find_if(m_enemies.begin(), m_enemies.end(),
                [id](const Enemy& target) { return target.id == id; });
            if (enemy != m_enemies.end() && enemy->health > 0 &&
                (enemy->blockedBy == shot->source.cell || CoversEnemy(shot->source, *enemy))) {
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
                const auto hitEnemy = [](Enemy& target, int damage) {
                    DamageEnemy(target, damage);
                };
                hitEnemy(*enemy, shot->damage);
                if (shot->source.preset == TowerPreset::Fan) {
                    for (auto& target : m_enemies) {
                        const glm::vec3 delta = target.position - enemy->position;
                        if (&target != &*enemy && target.health > 0 &&
                            glm::dot(delta, delta) <= kSplashRadius * kSplashRadius) {
                            hitEnemy(target, std::max(1, shot->damage / 2));
                        }
                    }
                } else if (shot->source.preset == TowerPreset::Slow) {
                    enemy->slowedRemaining = kSlowSeconds;
                }
            }
            shot = m_projectiles.erase(shot);
        } else {
            shot->position += offset * (step / distance);
            ++shot;
        }
    }

    for (const Enemy& enemy : m_enemies) {
        if (enemy.health == 0) {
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
            m_projectiles.push_back({muzzle, 0, placement, TowerAttack(tower), pillar->cell});
            tower.cooldown = interval;
            continue;
        }

        const glm::vec3 center = TowerBase(placement.cell);
        const Enemy* target = nullptr;
        float closest = std::numeric_limits<float>::infinity();
        for (const Enemy& enemy : m_enemies) {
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
            m_projectiles.push_back({muzzle, target->id, placement, TowerAttack(tower), std::nullopt});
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

void Game::Reset() {
    m_towers.clear();
    m_boxes.clear();
    m_pads.clear();
    m_rocks.clear();
    m_pillars.clear();
    for (std::size_t i = 0; i < m_levelConfig.pillarCells.size(); ++i) {
        Pillar pillar{m_levelConfig.pillarCells[i]};
        pillar.yawDegrees = m_levelConfig.PillarYawAt(i);
        m_pillars.push_back(pillar);
    }
    m_enemies.clear();
    m_pendingBursts.clear();
    m_pendingBurstWaves.clear();
    m_fallingEnemies.clear();
    m_projectiles.clear();
    m_phase = Phase::Build;
    m_wave = {};
    RebuildCustomSchedule();
    m_nextEnemyId = 1;
    m_baseHealth = m_maxBaseHealth;
    m_kills = 0;
    m_cost = m_initialCost;
    m_costProgress = 0.0;
    m_redeploy.fill(0.0F);
    m_paused = false;
    m_demoLightening = false;
    m_speed = 1;
    m_terrainNotice = nullptr;
    m_terrainNoticeTime = 0.0F;
    m_environment.Reset();
    if (m_levelConfig.defaultAtmosphere.environment != EnvironmentState::Normal) {
        m_environment.Force(m_levelConfig.defaultAtmosphere.environment);
    }
    if (m_levelConfig.defaultAtmosphere.tideLevel &&
        m_environment.State() == EnvironmentState::Tide) {
        m_environment.SetTideLevel(*m_levelConfig.defaultAtmosphere.tideLevel);
    }
    ResetResonance();
    m_routes = BuildRoutes(m_boxes, m_rocks);
}
