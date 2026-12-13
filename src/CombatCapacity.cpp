#include "Game.h"

#include <algorithm>

void Game::PrepareCombatStorage() {
    auto& p = m_capacity;
    p.gridCells = static_cast<std::size_t>(m_grid.CellsX()) * m_grid.CellsZ();
    if (!p.gridCells || p.gridCells > p.gridLimit) throw std::length_error("combat grid exceeds 768 cells");

    const auto charge = [&](std::size_t count, std::size_t stride) {
        if (count > (p.byteLimit - p.budgetBytes) / stride)
            throw std::length_error("combat storage exceeds 128 MiB");
        p.budgetBytes += count * stride;
    };
    m_levelConfig.ValidateEnemyTemplates();
    m_levelConfig.ValidateObstacles(m_grid);
    charge(1, sizeof(Game));
    // Charge the authored combat tables and their normalized schedule before
    // copying any waypoint arrays. The renderer and editor own separate budgets.
    charge(Templates().size(), sizeof(EnemyTemplate));
    for (const auto& tpl : Templates()) {
        if (tpl.splitTemplateIndex < -1 || tpl.splitTemplateIndex >= static_cast<int>(Templates().size()))
            throw std::invalid_argument("invalid split template index");
        if (tpl.carrierCapacity < 0 || tpl.carrierCapacity > Enemy::kMaxCarrierPassengers)
            throw std::length_error("invalid carrier capacity");
        charge(tpl.name.size(), 1);
        charge(tpl.tags.size(), sizeof(std::string));
        for (const auto& tag : tpl.tags) charge(tag.size(), 1);
    }
    charge(m_levelConfig.waves.size(), sizeof(WaveRuntime) + 2 * sizeof(Wave));
    for (const auto& wave : m_levelConfig.waves) {
        charge(wave.name.size(), 2);
        charge(wave.groups.size(), 2 * sizeof(WaveSpawnGroup));
        for (const auto& group : wave.groups) charge(group.waypoints.size(), 2 * sizeof(PathWaypoint));
    }
    charge(m_levelConfig.spawnEvents.size(), sizeof(SpawnEvent) + sizeof(WaveSpawnGroup));
    for (const auto& event : m_levelConfig.spawnEvents) charge(event.waypoints.size(), 2 * sizeof(PathWaypoint));
    if (m_levelConfig.waves.empty() && !m_levelConfig.spawnEvents.empty())
        charge(1, sizeof(WaveRuntime) + sizeof(Wave));
    m_effectiveWaves = BuildEffectiveWaves(m_levelConfig);
    const auto add = [&](std::size_t count, std::size_t children) {
        if (count > (p.enemyLimit - p.maxEnemies) / (1 + children))
            throw std::length_error("enemy capacity exceeds 16384 including death spawns");
        p.scheduledEnemies += count;
        p.maxEnemies += count * (1 + children);
    };
    if (m_usesLegacyWavePlan && m_effectiveWaves.empty()) {
        for (const auto& wave : kWavePlan) {
            for (std::size_t i = 0; i < wave.count; ++i) {
                const bool sheep = wave.spawns[i].archetype == kArmored;
                add(1, sheep ? kLambBurstCount : 0);
                if (sheep) ++p.maxLegacyBursts;
            }
        }
    }
    for (const auto& wave : m_effectiveWaves) {
        for (const auto& group : wave.groups) {
            const auto idx = std::clamp(group.enemyTemplateId, 0, static_cast<int>(Templates().size()) - 1);
            const auto& tpl = Templates()[static_cast<std::size_t>(idx)];
            if (tpl.splitCount < 0 || tpl.splitCount > 16)
                throw std::length_error("invalid split count");
            const auto n = static_cast<std::size_t>(std::max(1, group.count));
            const bool split = tpl.deathrattle == DeathrattleKind::Split;
            // SpawnDeathBursts creates children without inherited death rattles.
            const std::size_t children = split ? (tpl.splitCount ? tpl.splitCount : kLambBurstCount) : 0;
            add(n, children);
            if (children && tpl.splitTemplateIndex >= 0 &&
                Templates()[static_cast<std::size_t>(tpl.splitTemplateIndex)].carrierCapacity > 0)
                p.carrierSlots += n * children * Enemy::kMaxCarrierPassengers;
            if (split) p.maxSplits += n;
            // Passengers stay in m_enemies. Their IDs are inline in Enemy.
            if (tpl.carrierCapacity) p.carrierSlots += n * Enemy::kMaxCarrierPassengers;
        }
    }
    charge(p.scheduledEnemies, sizeof(ScheduledSpawn));
    const auto volleys = [](unsigned interval) {
        return (kMaxProjectileLifetimeTicks + interval - 1) / interval;
    };
    std::size_t firingSites = 0, timeBound = 0, vanguardSites = 0;
    const float maxWater = std::max(Environment::kHighWater,
        m_levelConfig.defaultAtmosphere.tideLevel.value_or(Environment::kHighWater));
    for (int z = 0; z < m_grid.CellsZ(); ++z) {
        for (int x = 0; x < m_grid.CellsX(); ++x) {
            const TileCoord cell{x, z};
            const auto& tile = m_grid.At(cell);
            const auto kind = tile.kind;
            const bool pad = tile.height < maxWater &&
                (kind == TileKind::Ground || kind == TileKind::Path ||
                 kind == TileKind::Pit || kind == TileKind::Build);
            const bool portal = IsPortalCell(cell);
            const bool site = pad || (!portal && (IsGroundDeployable(kind) || IsHighGroundDeployable(kind)));
            if (site) ++p.deployableCells;
            // Legacy haste: ceil(.72 * .65 * 60) ticks. Legacy waves can also
            // call FireTowers on M1 ground towers on special walkable cells.
            const bool ground = IsGroundWalkable(kind) || kind == TileKind::Fence ||
                std::find(m_levelConfig.pillarCells.begin(), m_levelConfig.pillarCells.end(), cell)
                    != m_levelConfig.pillarCells.end();
            if (site || (!portal && ground)) {
                ++firingSites;
                timeBound += kMaxProjectileLifetimeTicks; // at most one Legacy shot per tick
                p.maxProjectiles += volleys(tile.effect == TileEffect::Haste ? 29 : 44);
            }
            if (portal) continue;
            // Fastest fan volley: 30 animation frames, five arrows. A skill
            // launch can interrupt an attack once per six seconds.
            const bool high = kind == TileKind::Build && tile.height > 0.0F;
            if (pad || high) {
                p.maxProjectiles += 5 * volleys(60) + volleys(360);
                timeBound += 5 * volleys(24); // even a fresh sniper needs 12 animation frames
            }
            // Last horse: up to 64 delay ticks + eight 6-tick steps + launch. Even replacing
            // the tower requires a fresh 24-frame windup for each group of four.
            if (pad || ground || (kind == TileKind::Build && !high)) ++vanguardSites;
        }
    }
    p.maxStampedes = vanguardSites * 4 * ((120 + 47) / 48);
    // A shot survives retirement. Split each site's 600-tick interval into
    // deployment segments. ceil(a/d)+ceil(b/d) <= ceil((a+b)/d)+1:
    // another segment costs at most one Legacy, five fan and one skill shot.
    // Starting inventory refunds <= 7 per site. New purchases cost >= 4 net
    // even after refunds. A bounty pays once per enemy, including children.
    const auto replacements = [&](std::size_t cash, std::size_t inventory) {
        const auto income = volleys(60) + 2 * p.maxEnemies + 3 * volleys(48) * vanguardSites;
        return (cash + inventory * 7 + income) / 4;
    };
    const auto first = replacements(static_cast<std::size_t>(m_initialCost), 0);
    const auto rolling = replacements(kMaxCost, firingSites);
    p.maxProjectiles = std::min(timeBound, p.maxProjectiles + 7 * std::max(first, rolling));
    // Conservative per-cell allowance for grid copies, four flow fields,
    // light, resonance, BFS queues and tower-removal scratch.
    charge(p.gridCells, 512);
    charge(m_levelConfig.portals.size(), 4 * sizeof(PortalPair));
    const auto pool = [&](auto& v, std::size_t count) {
        charge(count, sizeof(v.front()));
        v.reserve(count);
    };
    pool(m_enemies, p.maxEnemies);
    pool(m_deaths, p.maxEnemies);
    pool(m_fallingEnemies, p.maxEnemies);
    pool(m_pendingSplits, p.maxSplits);
    pool(m_pendingBursts, p.maxLegacyBursts);
    pool(m_crushed, p.maxEnemies);
    pool(m_burntOut, p.gridCells);
    pool(m_destroyed, p.gridCells);
    pool(m_splashDestroyed, p.gridCells);
    pool(m_towers, p.gridCells);
    pool(m_pillars, m_levelConfig.pillarCells.size());
    charge(m_levelConfig.breachableRocks.size(), sizeof(BreachableRockSpec));
    pool(m_breachableRocks, m_levelConfig.breachableRocks.size());
    pool(m_stoneIndex, p.gridCells);
    pool(m_obstacleDestroyed, p.gridCells);
    m_stoneIndex.resize(p.gridCells, -1);
    m_obstacleDestroyed.resize(p.gridCells);
    pool(m_boxes, p.gridCells);
    pool(m_pads, p.gridCells);
    pool(m_rocks, p.gridCells);
    pool(m_goldenTiles, p.gridCells);
    pool(m_stampedes, p.maxStampedes);
    const auto groups = p.maxStampedes / 4;
    const auto words = (p.maxEnemies + 63) / 64;
    static_assert(CombatCapacityPlan::gridLimit * 3 < UINT16_MAX);
    pool(m_steedGroups, groups);
    m_steedGroups.resize(groups);
    // Both factors are bounded by gridLimit*3 and ceil(enemyLimit/64).
    pool(m_steedHits, groups * words);
    m_steedHits.resize(groups * words);
    pool(m_projectiles, p.maxProjectiles);
}
