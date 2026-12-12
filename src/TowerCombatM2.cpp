// M2 核心机制：模式切换 / 禾田铺场 / 悬赏减 CD / 双刃祈愿。
#include "Game.h"

#include <algorithm>
#include <cmath>

namespace {

std::size_t ClassIndex(td::TowerClass cls) {
    return static_cast<std::size_t>(cls);
}

constexpr float kM1RedeploySeconds = 10.0F;
constexpr float kM1RedeployReductionCap = 4.0F;
constexpr float kGoldenSpreadSeconds = 4.0F;
constexpr float kGoldenLingerSeconds = 4.0F;
constexpr float kGoldenHealSeconds = 2.0F;

bool SupportsGoldenTiles(const Tile& tile) {
    switch (tile.kind) {
        case TileKind::Path:
        case TileKind::Start:
        case TileKind::Goal:
        case TileKind::Ground:
        case TileKind::Build:
        case TileKind::Fence:
        case TileKind::NoDeployGround:
            return true;
        case TileKind::Pit:
        case TileKind::Void:
        case TileKind::Obstacle:
        case TileKind::NoDeployHighGround:
            return false;
    }
    return false;
}

} // namespace

float Game::M1RedeployRemaining(td::TowerClass cls) const {
    return m_redeployM1[ClassIndex(cls)];
}

float Game::M1RedeployReduced(td::TowerClass cls) const {
    return m_redeployReducedM1[ClassIndex(cls)];
}

bool Game::SwitchTowerModeM1(TileCoord cell, td::TowerMode mode) {
    const auto tower = std::find_if(m_towers.begin(), m_towers.end(),
        [cell](const Tower& candidate) { return candidate.placement.cell == cell; });
    if (tower == m_towers.end() || !tower->m1Combat) {
        return false;
    }
    return td::TrySwitchTowerMode(tower->combat, mode);
}

bool Game::HasGoldenTile(TileCoord cell) const {
    for (const GoldenTile& tile : m_goldenTiles) {
        if (tile.cell == cell) {
            return true;
        }
    }
    return false;
}

void Game::EnsureGoldenTile(TileCoord cell, std::uint32_t ownerId) {
    for (auto& tile : m_goldenTiles) {
        if (tile.cell == cell) {
            tile = {cell, ownerId, 0.0F, false};
            return;
        }
    }
    CheckedPush(m_goldenTiles, {cell, ownerId, 0.0F, false});
}

void Game::SpreadGoldenTile(const Tower& owner) {
    const TileCoord origin = owner.placement.cell;
    if (!m_grid.Contains(origin)) {
        return;
    }
    const std::uint32_t ownerId = static_cast<std::uint32_t>(owner.deployOrder);
    const float baseHeight = m_grid.At(origin).height;
    // M3 封顶：只用 owner 自己那 3×3，每次触发按"正交优先、四角次之"铺 1 格，铺满即停。
    static constexpr TileCoord kOrder[9] = {
        {0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
    for (const TileCoord step : kOrder) {
        const TileCoord cell{origin.x + step.x, origin.z + step.z};
        if (!m_grid.Contains(cell)) continue;
        const Tile& tile = m_grid.At(cell);
        if (!SupportsGoldenTiles(tile)) continue;
        if (std::abs(tile.height - baseHeight) > 1.0F) continue;
        if (HasGoldenTile(cell)) continue;
        EnsureGoldenTile(cell, ownerId);
        return; // 一次只铺一格
    }
}

void Game::UpdateGoldenTiles(float deltaSeconds) {
    if (m_goldenTiles.empty()) {
        return;
    }
    for (GoldenTile& tile : m_goldenTiles) {
        const bool ownerAlive = std::any_of(m_towers.begin(), m_towers.end(),
            [&tile](const Tower& tower) {
                return tower.m1Combat && tower.cls == td::TowerClass::Defender &&
                       static_cast<std::uint32_t>(tower.deployOrder) == tile.ownerId;
            });
        if (!ownerAlive) {
            if (!tile.decaying) {
                tile.decaying = true;
                tile.lingerRemaining = kGoldenLingerSeconds;
            }
            tile.lingerRemaining = std::max(0.0F, tile.lingerRemaining - deltaSeconds);
        }
    }
    m_goldenTiles.erase(std::remove_if(m_goldenTiles.begin(), m_goldenTiles.end(),
        [](const GoldenTile& tile) { return tile.decaying && tile.lingerRemaining <= 0.0F; }),
        m_goldenTiles.end());
}

void Game::HealTowerFromGoldenTiles(float deltaSeconds) {
    if (m_goldenTiles.empty()) {
        return;
    }
    for (Tower& tower : m_towers) {
        if (!tower.m1Combat || !HasGoldenTile(tower.placement.cell)) {
            continue;
        }
        // 禾田 HoT 不叠加：同一格有任意片禾田就按单一速率结算。
        tower.goldenHealProgress += deltaSeconds;
        while (tower.goldenHealProgress >= kGoldenHealSeconds) {
            tower.goldenHealProgress -= kGoldenHealSeconds;
            if (tower.health < kTowerHealth) {
                tower.health += 1;
            }
        }
    }
}

void Game::ApplyPrayer(Enemy& enemy, td::PrayerMode mode, float seconds, std::uint32_t sourceId) {
    // 禁律 / 浮律整体绑定、互斥覆盖：旧代价不残留。
    enemy.prayer.mode = mode;
    enemy.prayer.remainingTime = std::max(0.0F, seconds);
    enemy.prayer.sourceId = sourceId;
    if (mode == td::PrayerMode::Weightless) {
        enemy.resonantMarked = true; // 浮律挂共鸣标记，供狙击精准模式优先锁定
    } else {
        enemy.resonantMarked = false; // 禁律覆盖后旧标记不残留
    }
}

void Game::ReduceM1RedeployOnBounty() {
    for (std::size_t i = 0; i < m_redeployM1.size(); ++i) {
        if (m_redeployM1[i] <= 0.0F) {
            continue; // 卡片未冷却不储存减 CD
        }
        const float allowed = kM1RedeployReductionCap - m_redeployReducedM1[i];
        if (allowed <= 0.0F) {
            continue;
        }
        const float cut = std::min({1.0F, m_redeployM1[i], allowed});
        m_redeployM1[i] -= cut;
        m_redeployReducedM1[i] += cut;
    }
}

void Game::TickGoldenSpread(float deltaSeconds) {
    for (Tower& tower : m_towers) {
        if (!tower.m1Combat || tower.cls != td::TowerClass::Defender) {
            continue;
        }
        tower.goldenSpreadTimer += deltaSeconds;
        while (tower.goldenSpreadTimer >= kGoldenSpreadSeconds) {
            tower.goldenSpreadTimer -= kGoldenSpreadSeconds;
            SpreadGoldenTile(tower);
        }
    }
}

void Game::TickM1Redeploy(float deltaSeconds) {
    for (float& remaining : m_redeployM1) {
        remaining = std::max(0.0F, remaining - deltaSeconds);
    }
    for (std::size_t i = 0; i < m_redeployM1.size(); ++i) {
        if (m_redeployM1[i] <= 0.0F) {
            m_redeployReducedM1[i] = 0.0F; // 冷却结束即清零本轮已减秒数
        }
    }
}
