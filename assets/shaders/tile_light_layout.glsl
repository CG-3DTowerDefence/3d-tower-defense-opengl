const int TileSize = 16;
const uint MaxLightsPerTile = 128u;
const float SceneBackgroundDepth = 0.99999;

struct TileLightList {
    uint count;
    uint indices[MaxLightsPerTile];
};

uint TileIndex(uvec2 cell, uint columns) {
    return cell.y * columns + cell.x;
}
