#pragma once

#include "MapGrid.h"

#include <glm/glm.hpp>

#include <optional>
#include <vector>

enum class TowerType {
    SingleTarget = 0,
    Splash = 1,
    Slow = 2,
};

inline constexpr int kTowerTypeCount = 3;
inline constexpr int kInitialDp = 10;
inline constexpr int kDpCap = 40;
inline constexpr float kDpIntervalSeconds = 1.5F;
inline constexpr int kMaxTowerLevel = 2;

struct TowerDefinition {
    TowerType type;
    const char* displayName;  // UTF-8，中文工作名
    int cost;
    int upgradeCost;
    glm::vec3 color;
    glm::vec3 size;  // 宽、高、深，单位是世界单位
};

struct TowerInstance {
    int id = 0;
    TowerType type = TowerType::SingleTarget;
    TileCoord cell;
    int level = 1;
    int investedDp = 0;
};

enum class PlaceError {
    None,
    NotBuildable,
    Occupied,
    NotEnoughDp,
};

// 防御塔的纯逻辑层：DP、回复、占格、放置/升级/出售。
// 不依赖 OpenGL，可以直接做无窗口测试。
class TowerSystem {
public:
    explicit TowerSystem(const MapGrid& grid);

    static constexpr int TypeCount() { return kTowerTypeCount; }
    const TowerDefinition& Definition(TowerType type) const;

    // 输入：本帧时长（秒）。推进 DP 自然回复。
    void Update(float deltaSeconds);

    int Dp() const { return m_dp; }
    int DpCap() const { return kDpCap; }
    float RegenProgress() const;

    bool CanAfford(TowerType type) const;
    PlaceError CheckPlacement(TowerType type, const TileCoord& cell) const;

    // 成功时返回新塔的 id；失败返回空。
    std::optional<int> Place(TowerType type, const TileCoord& cell);

    bool Upgrade(int towerId);
    int SellRefund(int towerId) const;
    bool Sell(int towerId);

    const std::vector<std::optional<TowerInstance>>& Towers() const {
        return m_towers;
    }

private:
    bool InBounds(const TileCoord& cell) const;
    int Index(const TileCoord& cell) const;
    TowerInstance* FindTower(int towerId);
    const TowerInstance* FindTower(int towerId) const;

    MapGrid m_grid;
    std::vector<std::optional<TowerInstance>> m_towers;
    std::vector<bool> m_buildable;

    int m_dp = kInitialDp;
    float m_dpTimer = 0.0F;
    int m_nextTowerId = 1;
};
