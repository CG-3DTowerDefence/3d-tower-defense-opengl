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
      m_routes(m_grid, m_levelConfig.goalCell, m_boxes, std::nullopt, m_levelConfig.portals),
      m_initialCost(std::clamp(initialCost, 0, kMaxCost)), m_cost(m_initialCost) {
    for (const auto cell : m_levelConfig.pillarCells) {
        m_pillars.push_back(Pillar{cell});
    }
    ResetResonance();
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
    m_environment.Reconfigure(m_grid, m_levelConfig.entryCell);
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
    const bool road = tile.kind == TileKind::Path;
    if (tile.kind != TileKind::Build && !road) {
        return Placement::Blocked;
    }
    const bool raised = !road && tile.height > 0.0F;
    if (preset == TowerPreset::Fan ? (road || !raised) : raised) {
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
        const auto cell = m_grid.WorldToCell(enemy.position);
        if (!enemy.forced && cell && enemy.movementTarget != cell &&
            enemy.movementTarget != NextEnemyCell(*cell, m_routes)) {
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
    } else if (m_wave.Pending() == 0 && m_enemies.empty()) {
        m_phase = m_wave.PrepareNext() ? Phase::Intermission : Phase::Victory;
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
    m_wave.TickSpawns(deltaSeconds);
    while (const auto* spawn = m_wave.TakeSpawn()) {
        Enemy enemy{m_nextEnemyId++, m_grid.CellCenter(m_levelConfig.entryCell), m_routes.Next(m_levelConfig.entryCell)};
        enemy.archetype = spawn->archetype;
        enemy.health = enemy.MaxHealth();
        enemy.baseWeight = spawn->weight;
        enemy.pitImmune = spawn->pitImmune;
        m_enemies.push_back(enemy);
    }
}

void Game::QueueDeathBurst(const Enemy& enemy) {
    if (enemy.archetype == EnemyArchetype::Armored) {
        m_pendingBursts.push_back(enemy.position);
    }
}

void Game::SpawnDeathBursts() {
    for (const glm::vec3& origin : m_pendingBursts) {
        const TileCoord originCell = m_grid.WorldToCell(origin).value_or(m_levelConfig.entryCell);
        const auto target = NextEnemyCell(originCell, m_routes);
        for (int i = 0; i < kLambBurstCount; ++i) {
            const float angle = 2.0F * kPi * static_cast<float>(i) /
                                static_cast<float>(kLambBurstCount) + 0.45F;
            const glm::vec3 offset{std::cos(angle) * kLambBurstRadius, 0.0F,
                                   std::sin(angle) * kLambBurstRadius};
            Enemy lamb{m_nextEnemyId++, origin + offset, target};
            lamb.archetype = EnemyArchetype::Lamb;
            lamb.health = lamb.MaxHealth();
            lamb.baseWeight = 1;
            // Small stagger so the three lambs pop out one after another.
            lamb.spawnBurstElapsed = -0.06F * static_cast<float>(i);
            lamb.spawnOrigin = origin;
            m_enemies.push_back(lamb);
        }
    }
    m_pendingBursts.clear();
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
        const bool slowed = enemy.slowedRemaining > 0.0F;
        enemy.slowedRemaining = std::max(0.0F, enemy.slowedRemaining - deltaSeconds);
        float remaining = enemy.forced ? AdvanceForcedMotion(enemy, deltaSeconds) : deltaSeconds;
        while (remaining > 0.0F && enemy.movementTarget && enemy.health > 0) {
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
                    enemy.movementTarget = NextEnemyCell(portal->exitCell, m_routes);
                } else {
                    enemy.position = center;
                    enemy.movementTarget = NextEnemyCell(target, m_routes);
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
            float speed = EnemyStatsOf(enemy.archetype).speed * (slowed ? kSlowSpeed : 1.0F);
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
        if (enemy.health == 0) {
            ++m_kills;
            QueueDeathBurst(enemy);
        } else if (!enemy.movementTarget && m_grid.WorldToCell(enemy.position) == m_levelConfig.goalCell) {
            breachDamage += EnemyAttack(enemy);
        }
    }

    const auto removed = std::remove_if(m_enemies.begin(), m_enemies.end(),
        [this](const Enemy& enemy) {
            return enemy.health == 0 || (!enemy.movementTarget && m_grid.WorldToCell(enemy.position) == m_levelConfig.goalCell);
        });
    m_baseHealth = std::max(0, m_baseHealth - breachDamage);
    m_enemies.erase(removed, m_enemies.end());
}

void Game::DamageEnemy(Enemy& enemy, int damage) {
    enemy.health = std::max(0, enemy.health -
        std::max(1, damage - EnemyStatsOf(enemy.archetype).armor));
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
    const auto cell = m_grid.WorldToCell(enemy.position);
    return cell && CoversCell(tower, *cell);
}

void Game::Reset() {
    m_towers.clear();
    m_boxes.clear();
    m_pads.clear();
    m_rocks.clear();
    m_pillars.clear();
    for (const auto cell : m_levelConfig.pillarCells) {
        m_pillars.push_back(Pillar{cell});
    }
    m_enemies.clear();
    m_pendingBursts.clear();
    m_fallingEnemies.clear();
    m_projectiles.clear();
    m_phase = Phase::Build;
    m_wave = {};
    m_nextEnemyId = 1;
    m_baseHealth = kInitialBaseHealth;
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
    ResetResonance();
    m_routes = RouteField(m_grid, m_levelConfig.goalCell, m_boxes, std::nullopt, m_levelConfig.portals);
}
