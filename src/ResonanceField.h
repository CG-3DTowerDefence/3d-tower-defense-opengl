#pragma once

#include "MapGrid.h"

#include <functional>

struct ResonanceTile {
    std::optional<double> nextSpread;
    double activatedAt = 0.0;
    float washRemaining = 0.0F;
};

class ResonanceField {
public:
    static constexpr double kSpreadSeconds = 2.5;
    static constexpr float kWashSeconds = 0.65F;
    static constexpr int kMaxCells = 36;

    struct CellRules {
        bool flooded;
        bool blocksSpread;
        bool suppressesSource;
    };
    using Query = std::function<CellRules(TileCoord)>;

    const ResonanceTile& At(const MapGrid& grid, TileCoord cell) const;
    bool Has(const MapGrid& grid, TileCoord cell) const;
    float Progress(const MapGrid& grid, TileCoord cell) const;
    double Time() const { return m_time; }
    void Reset(const MapGrid& grid, const TileCoord* seeds, std::size_t count);
    void Restart(const MapGrid& grid, TileCoord cell);
    void Update(const MapGrid& grid, float seconds, bool playing, const Query& query);

private:
    void Spread(const MapGrid& grid, double until, const Query& query);
    std::vector<ResonanceTile> m_tiles;
    int m_count = 0;
    double m_time = 0.0;
};
