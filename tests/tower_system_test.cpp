#include "MapGrid.h"
#include "TowerSystem.h"

#include <iostream>

namespace {

int g_failures = 0;

void Expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++g_failures;
    }
}

} // namespace

int main() {
    const MapGrid grid(16, 8, 1.0F);

    {
        TowerSystem towers(grid);
        Expect(towers.Dp() == kInitialDp, "初始 DP");
        Expect(towers.DpCap() == kDpCap, "DP 上限");

        towers.Update(1.0F);
        Expect(towers.Dp() == kInitialDp, "不足一个回复间隔不涨费");
        towers.Update(0.5F);
        Expect(towers.Dp() == kInitialDp + 1, "满一个间隔涨 1 费");

        towers.Update(100.0F);
        Expect(towers.Dp() == kDpCap, "DP 到达上限后停止");
        Expect(towers.RegenProgress() == 1.0F, "满费时进度为 1");
    }

    {
        TowerSystem towers(grid);
        const TileCoord cell{2, 3};

        const auto id = towers.Place(TowerType::SingleTarget, cell);
        Expect(id.has_value(), "买得起时可以放置");
        Expect(towers.Dp() == kInitialDp - 4, "放置扣除费用");

        Expect(towers.CheckPlacement(TowerType::SingleTarget, cell) ==
                   PlaceError::Occupied,
               "同一格不能重复放置");

        Expect(towers.CheckPlacement(TowerType::SingleTarget, TileCoord{-1, 0}) ==
                   PlaceError::NotBuildable,
               "地图外不可建造");

        const auto tower = towers.Towers()[static_cast<std::size_t>(
            cell.z * grid.CellsX() + cell.x)];
        Expect(tower.has_value(), "塔实例写入格子");
        if (tower.has_value()) {
            Expect(tower->id == *id, "实例 id 与返回值一致");
            Expect(tower->level == 1, "新塔为 1 级");
            Expect(tower->investedDp == 4, "累计投入为建造费用");
        }
    }

    {
        TowerSystem towers(grid);
        const auto first = towers.Place(TowerType::Splash, TileCoord{0, 0});
        Expect(first.has_value(), "溅射塔放置成功");
        Expect(towers.Dp() == 4, "溅射塔扣 6 费");

        Expect(towers.CheckPlacement(TowerType::Splash, TileCoord{1, 0}) ==
                   PlaceError::NotEnoughDp,
               "费用不足时不能放置");
        Expect(!towers.Place(TowerType::Splash, TileCoord{1, 0}).has_value(),
               "费用不足时 Place 返回空");
    }

    {
        TowerSystem towers(grid);
        const TileCoord cell{5, 4};
        const auto id = towers.Place(TowerType::SingleTarget, cell);
        Expect(id.has_value(), "升级测试：放置成功");

        Expect(towers.Upgrade(*id), "第一次升级成功");
        Expect(towers.Dp() == kInitialDp - 4 - 4, "升级扣除升级费用");
        Expect(!towers.Upgrade(*id), "不能超过 2 级");

        const int refund = towers.SellRefund(*id);
        Expect(refund == 5, "返还总投入 8 的 70% 向下取整为 5");
        Expect(towers.Sell(*id), "出售成功");
        Expect(towers.Towers()[static_cast<std::size_t>(
                   cell.z * grid.CellsX() + cell.x)]
                   .has_value() == false,
               "出售后格子清空");
    }

    {
        TowerSystem towers(grid);
        const auto id = towers.Place(TowerType::Splash, TileCoord{7, 2});
        Expect(id.has_value(), "出售测试：放置成功");
        towers.Update(100.0F);
        Expect(towers.Dp() == kDpCap, "出售前 DP 已满");
        Expect(towers.Sell(*id), "满费时也能出售");
        Expect(towers.Dp() == kDpCap, "出售返还不会超过上限");
    }

    if (g_failures == 0) {
        std::cout << "tower_system_test: OK\n";
        return 0;
    }

    std::cerr << "tower_system_test: " << g_failures << " failure(s)\n";
    return 1;
}
