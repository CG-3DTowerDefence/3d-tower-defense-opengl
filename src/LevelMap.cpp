#include "LevelMap.h"

#include <stdexcept>

#include <array>
#include <utility>
#include <algorithm>
#include <cmath>
#include <vector>

namespace {

// Level 1: Classic Test Arena (preserved byte-for-byte identical for 10/10 CTest compatibility).
constexpr std::array<TileCoord, 6> kMainRoute{{
    kEntryCell, {4, 5}, {4, 2}, {10, 2}, {10, 5}, kGoalCell,
}};
constexpr std::array<TileCoord, 4> kNorthBranch{{{5, 2}, {5, 0}, {9, 0}, {9, 2}}};
constexpr std::array<TileCoord, 4> kSouthBranch{{{10, 5}, {10, 7}, {13, 7}, {13, 5}}};
constexpr std::array<TileCoord, 4> kAdjacent{{{-1, 0}, {1, 0}, {0, -1}, {0, 1}}};
constexpr std::array<TileCoord, 8> kObstacles{{
    {2, 1}, {6, 6}, {7, 6}, {12, 1}, {13, 1}, {14, 7}, {2, 0}, {14, 1},
}};
constexpr std::array<TileCoord, 11> kBoxSites{{
    {4, 4}, {6, 2}, {8, 2}, {5, 1}, {7, 0}, {9, 1},
    {11, 5}, {12, 5}, {10, 6}, {11, 7}, {13, 6},
}};

// Level 2: Fungi Old Dam (3-tier dramatic vertical drop + 2 paired portals + twin 2-story waterfalls).
//   Tier 3 (Cols 0..3): Upstream High Dam Crest (Road Y = +1.60, High-Ground Y = +2.20)
//   Tier 1 (Cols 4..10): Deep River Valley (Road Y = 0.00, Mid Piers Y = +0.75, Pits Y = -0.90)
//   Tier 2 (Cols 11..15): East Elevated Terrace (Road Y = +0.90, High-Ground Y = +1.50)
constexpr TileCoord kDamEntryCell{0, 4};
constexpr TileCoord kDamGoalCell{15, 3};

constexpr std::array<TileCoord, 3> kDamTier3Route{{kDamEntryCell, {3, 4}, {3, 3}}}; // Ends at Portal A Entry {3,3}
constexpr std::array<TileCoord, 6> kDamValleyMain{{{4, 3}, {4, 2}, {6, 2}, {6, 5}, {10, 5}, {10, 4}}};
constexpr std::array<TileCoord, 4> kDamValleyNorth{{{4, 2}, {4, 1}, {10, 1}, {10, 4}}};
constexpr std::array<TileCoord, 5> kDamValleySouth{{{4, 3}, {4, 6}, {9, 6}, {9, 5}, {10, 5}}};
constexpr std::array<TileCoord, 3> kDamTier2Main{{{11, 2}, {11, 3}, kDamGoalCell}};
constexpr std::array<TileCoord, 4> kDamTier2South{{{12, 3}, {12, 5}, {14, 5}, {14, 3}}};

constexpr std::array<TileCoord, 10> kDamBoxSites{{
    {5, 1}, {7, 1}, {9, 1},
    {5, 6}, {7, 6}, {9, 6},
    {6, 3}, {6, 4},
    {13, 3}, {13, 5},
}};

template <std::size_t N>
void AppendRoute(std::vector<TileCoord>& cells, const std::array<TileCoord, N>& corners) {
    cells.push_back(corners.front());
    for (std::size_t i = 1; i < corners.size(); ++i) {
        TileCoord cell = corners[i - 1];
        const TileCoord end = corners[i];
        while (!(cell == end)) {
            if (cell.x != end.x) {
                cell.x += cell.x < end.x ? 1 : -1;
            } else {
                cell.z += cell.z < end.z ? 1 : -1;
            }
            cells.push_back(cell);
        }
    }
}

MapGrid CreateClassicMap() {
    MapGrid grid(16, 8, 1.0F);
    std::vector<TileCoord> roads;
    AppendRoute(roads, kMainRoute);
    AppendRoute(roads, kNorthBranch);
    AppendRoute(roads, kSouthBranch);
    for (const auto cell : roads) {
        for (const auto offset : kAdjacent) {
            const TileCoord neighbor{cell.x + offset.x, cell.z + offset.z};
            if (grid.Contains(neighbor)) {
                const float height = (neighbor.x + neighbor.z) % 3 == 0 ? 1.0F : 0.0F;
                grid.SetTile(neighbor, {TileKind::Build, height});
            }
        }
    }
    for (const auto cell : kObstacles) {
        grid.SetTile(cell, {TileKind::Obstacle, 0.75F});
    }
    for (const auto cell : roads) {
        grid.SetTile(cell, {TileKind::Path, 0.0F});
    }
    for (const auto cell : kBoxSites) {
        Tile tile = grid.At(cell);
        tile.boxAllowed = tile.kind == TileKind::Path;
        grid.SetTile(cell, tile);
    }
    grid.SetTile(kEntryCell, {TileKind::Start, 0.0F});
    grid.SetTile(kGoalCell, {TileKind::Goal, 0.0F, false, TileEffect::Originium});
    grid.SetTile(kPillarCell, {TileKind::Obstacle, 0.0F});
    grid.SetTile(kPillarAttackCell, {TileKind::Build, 0.0F});
    grid.SetTile(kPitCell, {TileKind::Pit, MapGrid::kPitDepth});
    grid.SetTile(kDisplacementPitCell, {TileKind::Pit, MapGrid::kPitDepth});
    grid.SetTile(kPullDemoCell, {TileKind::Build, 0.0F});
    grid.SetTile(kLandingCell, {TileKind::Build, 0.0F});
    for (const auto& [cell, effect] : std::array<std::pair<TileCoord, TileEffect>, 5>{{
        {kOriginiumTowerCell, TileEffect::Originium}, {kHealTowerCell, TileEffect::Heal},
        {kHasteTowerCell, TileEffect::Haste}, {{7, 2}, TileEffect::Originium},
        {{12, 5}, TileEffect::Haste},
    }}) {
        Tile tile = grid.At(cell);
        tile.effect = effect;
        grid.SetTile(cell, tile);
    }
    return grid;
}

MapGrid CreateFungiOldDamMap() {
    MapGrid grid(16, 8, 1.0F);

    // -----------------------------------------------------------------------
    // TIER 3 (Cols 0..3): Upstream High Concrete Dam (Road Y=+1.60, High-Ground Y=+2.20)
    // -----------------------------------------------------------------------
    for (int z = 0; z < 8; ++z) {
        for (int x = 0; x <= 3; ++x) {
            grid.SetTile({x, z}, {TileKind::Build, 2.20F});
        }
    }
    // Twin upstream spillway troughs at Y=+1.60 dropping across Y=+0.85 concrete lip into Y=0.00 valley!
    grid.SetTile({0, 1}, {TileKind::Obstacle, 1.60F});
    grid.SetTile({1, 1}, {TileKind::Obstacle, 1.60F}); // North Spring A
    grid.SetTile({2, 1}, {TileKind::Obstacle, 1.60F});
    grid.SetTile({3, 1}, {TileKind::Obstacle, 0.85F}); // Stepped waterfall lip
    grid.SetTile({0, 6}, {TileKind::Obstacle, 1.60F});
    grid.SetTile({1, 6}, {TileKind::Obstacle, 1.60F}); // South Spring B
    grid.SetTile({2, 6}, {TileKind::Obstacle, 1.60F});
    grid.SetTile({3, 6}, {TileKind::Obstacle, 0.85F}); // Stepped waterfall lip
    // Giant stained-glass mushroom plinths on the lofty dam corners (Y=+2.20)
    grid.SetTile({0, 0}, {TileKind::Obstacle, 2.20F});
    grid.SetTile({0, 7}, {TileKind::Obstacle, 2.20F});
    // Dam face buttress beside Portal A entry
    grid.SetTile({3, 2}, {TileKind::Obstacle, 1.60F});

    std::vector<TileCoord> tier3Roads;
    AppendRoute(tier3Roads, kDamTier3Route);
    for (const auto cell : tier3Roads) {
        grid.SetTile(cell, {TileKind::Path, 1.60F});
    }
    grid.SetTile(kDamEntryCell, {TileKind::Start, 1.60F});

    // -----------------------------------------------------------------------
    // TIER 1 (Cols 4..10): Mid-Downstream Deep River Valley (Road Y=0.00, Piers Y=+0.75)
    // -----------------------------------------------------------------------
    for (int z = 0; z < 8; ++z) {
        for (int x = 4; x <= 10; ++x) {
            grid.SetTile({x, z}, {TileKind::Build, 0.0F});
        }
    }
    // Mid-height dam piers (Y=+0.75) flanking the valley (leave {5,3} open at Y=0.00 so Portal A exit {4,3} has a sweeping vista!)
    constexpr std::array<TileCoord, 6> kValleyPiers{{
        {4, 0}, {5, 0}, {9, 0}, {10, 0},
        {6, 7}, {8, 7},
    }};
    for (const auto cell : kValleyPiers) {
        grid.SetTile(cell, {TileKind::Build, 0.75F});
    }
    // Central 1-tile-wide thin concrete dam divider wall ({8,2..4}, Y=+1.05) for Step 16B Directional VXGI!
    for (int z = 2; z <= 4; ++z) {
        grid.SetTile({8, z}, {TileKind::Build, 1.05F});
    }
    // West side of thin wall ({7,2..4}): glowing mushroom garden plinths (Y=0.00)
    grid.SetTile({7, 2}, {TileKind::Obstacle, 0.0F});
    grid.SetTile({7, 3}, {TileKind::Obstacle, 0.0F});
    grid.SetTile({7, 4}, {TileKind::Obstacle, 0.0F});
    // South riverbank jelly plinths (Y=0.00)
    grid.SetTile({5, 7}, {TileKind::Obstacle, 0.0F});
    grid.SetTile({10, 7}, {TileKind::Obstacle, 0.0F});

    std::vector<TileCoord> valleyRoads;
    AppendRoute(valleyRoads, kDamValleyMain);
    AppendRoute(valleyRoads, kDamValleyNorth);
    AppendRoute(valleyRoads, kDamValleySouth);
    for (const auto cell : valleyRoads) {
        grid.SetTile(cell, {TileKind::Path, 0.0F});
    }
    // 2 Abyssal Spillway Drain Pits (Y = -0.90) & 2 Collapsible Old Dam Stone Pillars (Y = 0.00)
    grid.SetTile({5, 4}, {TileKind::Pit, MapGrid::kPitDepth});   // Upstream valley abyssal drain
    grid.SetTile({10, 6}, {TileKind::Pit, MapGrid::kPitDepth});  // Downstream valley abyssal drain
    grid.SetTile({5, 5}, {TileKind::Obstacle, 0.0F});            // Collapsible Dam Pillar 1
    grid.SetTile({9, 2}, {TileKind::Obstacle, 0.0F});            // Collapsible Dam Pillar 2

    // -----------------------------------------------------------------------
    // TIER 2 (Cols 11..15): East Elevated Dam Terrace (Road Y=+0.90, High-Ground Y=+1.50)
    // -----------------------------------------------------------------------
    for (int z = 0; z < 8; ++z) {
        for (int x = 11; x <= 15; ++x) {
            grid.SetTile({x, z}, {TileKind::Build, 1.50F});
        }
    }
    // Landmark stained-glass & jelly plinths on East Terrace
    grid.SetTile({13, 0}, {TileKind::Obstacle, 1.50F});
    grid.SetTile({14, 6}, {TileKind::Obstacle, 1.50F});
    grid.SetTile({13, 6}, {TileKind::Obstacle, 0.90F});
    // Solid concrete pier directly north of Portal B Exit {11,2} -> crisp Oblique Near-Plane Clip demo!
    grid.SetTile({11, 1}, {TileKind::Obstacle, 1.85F});

    std::vector<TileCoord> tier2Roads;
    AppendRoute(tier2Roads, kDamTier2Main);
    AppendRoute(tier2Roads, kDamTier2South);
    for (const auto cell : tier2Roads) {
        grid.SetTile(cell, {TileKind::Path, 0.90F});
    }
    grid.SetTile(kDamGoalCell, {TileKind::Goal, 0.90F, false, TileEffect::Originium});

    // Box sites (never on portal cells!)
    for (const auto cell : kDamBoxSites) {
        Tile tile = grid.At(cell);
        tile.boxAllowed = tile.kind == TileKind::Path;
        grid.SetTile(cell, tile);
    }

    // Gameplay floor effects (Originium, Heal, Haste) across all 3 tiers
    for (const auto& [cell, effect] : std::array<std::pair<TileCoord, TileEffect>, 5>{{
        {{5, 3}, TileEffect::Originium},
        {{6, 5}, TileEffect::Heal},
        {{2, 4}, TileEffect::Haste},
        {{12, 2}, TileEffect::Originium},
        {{13, 3}, TileEffect::Haste},
    }}) {
        Tile tile = grid.At(cell);
        tile.effect = effect;
        grid.SetTile(cell, tile);
    }
    return grid;
}

std::vector<PortalPair> BuildFungiOldDamPortals() {
    return {
        // Portal A (Cyan-Blue): Top Dam Crest (Y=+1.60) -> Foot of High Dam in Valley (Y=0.00)
        // Exit {4,3} sits directly in front of the solid Y=+1.60 dam wall {3,3} -> ideal Oblique Clip showcase!
        // The stored colors below are intentionally the original shipped sapphire values, so the
        // built-in level keeps its exact look while new pairs default to the 8-hue palette.
        PortalPair{0, {3, 3}, {4, 3}, Facing::South, Facing::East, {0.14F, 0.88F, 1.00F}},
        // Portal B (Violet-Gold): Valley End (Y=0.00) -> East Elevated Terrace (Y=+0.90)
        // Exit {11,2} sits directly in front of the solid Y=+1.85 concrete pier {11,1}!
        PortalPair{1, {10, 4}, {11, 2}, Facing::West, Facing::South, {0.82F, 0.34F, 1.00F}},
    };
}

std::vector<FungiPropSpec> BuildFungiOldDamProps() {
    std::vector<FungiPropSpec> props;
    props.reserve(56);

    // 7-hue psychedelic glowing mushroom palette (vivid, high-contrast against dark wet dam stone & umbrella shadows)
    constexpr glm::vec3 kCyan   {0.16F, 0.94F, 0.91F}; // #28F0E8 电光青
    constexpr glm::vec3 kMagenta{1.00F, 0.22F, 0.72F}; // #FF38B8 迷幻品红
    constexpr glm::vec3 kMint   {0.24F, 1.00F, 0.56F}; // #3CFF8F 荧光薄荷绿
    constexpr glm::vec3 kCoral  {1.00F, 0.42F, 0.36F}; // #FF6A5B 珊瑚蜜桃
    constexpr glm::vec3 kAmber  {1.00F, 0.78F, 0.22F}; // #FFC838 琥珀金
    constexpr glm::vec3 kViolet {0.64F, 0.36F, 1.00F}; // #A45CFF 霓虹紫罗兰
    constexpr glm::vec3 kAzure  {0.29F, 0.66F, 1.00F}; // #4AA8FF 冰海蓝

    // 1. Medium Psychedelic Bioluminescent Jelly Mushrooms (8 specimens across all 7 hues & 3 tiers!)
    props.push_back({FungiKind::Jelly, {7, 2}, {-0.10F,  0.05F}, 1.18F, 0.40F, kMagenta, true}); // Magenta (west of thin wall, beside giant shadow!)
    props.push_back({FungiKind::Jelly, {7, 4}, {-0.08F, -0.06F}, 1.12F, 2.20F, kCyan,    true}); // Electric Cyan (west of thin wall, beside giant shadow!)
    props.push_back({FungiKind::Jelly, {2, 2}, {-0.26F, -0.26F}, 0.78F, 1.15F, kMint,    true}); // Neon Mint (top dam north bank)
    props.push_back({FungiKind::Jelly, {2, 5}, {-0.26F,  0.26F}, 0.84F, 4.10F, kViolet,  true}); // Neon Violet (top dam south bank)
    props.push_back({FungiKind::Jelly, {5, 7}, { 0.02F, -0.06F}, 1.24F, 3.05F, kCoral,   true}); // Coral Peach (valley south wet riverbank)
    props.push_back({FungiKind::Jelly, {10, 7}, {0.06F, -0.04F}, 0.96F, 5.20F, kAmber,   true}); // Amber Gold (valley downstream riverbank)
    props.push_back({FungiKind::Jelly, {13, 6}, {0.04F,  0.04F}, 0.84F, 0.90F, kAzure,   true}); // Ice Azure (under SE giant umbrella shadow!)
    props.push_back({FungiKind::Jelly, {1, 0}, {-0.26F,  0.22F}, 0.70F, 1.85F, kAmber,   false});// Amber Glow (under NW giant umbrella shadow!)

    // 2. Giant Wide-Canopy Non-Emissive Warm Mushroom Orange Umbrellas (5 monumental landmarks: emissive = 0, broad crisp shadows!)
    // Natural warm orange-to-apricot gradient + creamy spots are baked in giant_jelly_cap, so near-white warm tints preserve pure cream spots!
    props.push_back({FungiKind::StainedGlass, {7, 3}, {-0.04F,  0.00F}, 1.32F, 0.25F, {1.00F, 0.95F, 0.90F}, false}); // Centerpiece Chanterelle Canopy (valley!)
    props.push_back({FungiKind::StainedGlass, {0, 0}, { 0.08F,  0.08F}, 1.18F, 0.80F, {1.00F, 0.92F, 0.84F}, false}); // Warm Tangerine Canopy (Tier 3 high dam NW)
    props.push_back({FungiKind::StainedGlass, {0, 7}, { 0.08F, -0.08F}, 1.16F, 2.35F, {0.98F, 0.90F, 0.84F}, false}); // Classic Orange Canopy (Tier 3 high dam SW)
    props.push_back({FungiKind::StainedGlass, {13, 0}, {0.00F,  0.04F}, 1.18F, 4.20F, {1.00F, 0.94F, 0.88F}, false}); // Warm Apricot-Orange Canopy (Tier 2 NE terrace)
    props.push_back({FungiKind::StainedGlass, {14, 6}, {-0.04F, 0.00F}, 1.14F, 5.45F, {0.96F, 0.89F, 0.82F}, false}); // Deep Chanterelle Canopy (Tier 2 SE terrace)

    // 3. MDI Psychedelic Glowing Small Jelly Clusters (42 multi-colored clusters in ONE MDI draw call!)
    // Strategically clustered UNDER giant umbrella cast shadows, along wet river edges & west of the thin dam wall!
    struct ClusterPlacement { TileCoord cell; glm::vec2 off; float sc; float yaw; glm::vec3 tint; bool light; };
    constexpr std::array<ClusterPlacement, 42> kClusters{{
        // Under Giant NW Amber Umbrella {0,0} shadow & Tier-3 north spillway edge
        {{0, 1}, { 0.12F, -0.22F}, 0.72F, 0.4F, kCyan,    false},
        {{1, 0}, { 0.28F, -0.28F}, 0.82F, 1.1F, kMagenta, false},
        {{0, 2}, {-0.30F,  0.26F}, 0.74F, 0.3F, kViolet,  false},
        {{2, 0}, { 0.28F, -0.28F}, 0.72F, 2.4F, kAmber,   false},
        {{3, 0}, {-0.26F, -0.28F}, 0.70F, 3.6F, kMint,    false},
        // Under Giant SW Indigo Umbrella {0,7} shadow & Tier-3 south spillway edge
        {{0, 6}, { 0.14F,  0.22F}, 0.74F, 2.1F, kMint,    false},
        {{0, 5}, {-0.30F, -0.26F}, 0.78F, 4.2F, kCoral,   false},
        {{1, 7}, { 0.26F,  0.26F}, 0.82F, 5.1F, kAmber,   false},
        {{2, 7}, { 0.26F,  0.24F}, 0.80F, 0.8F, kAzure,   false},
        {{3, 7}, {-0.24F,  0.26F}, 0.68F, 1.9F, kMagenta, false},
        {{3, 2}, { 0.26F, -0.26F}, 0.66F, 2.7F, kCoral,   false},
        {{3, 5}, { 0.26F,  0.26F}, 0.64F, 3.9F, kCyan,    false},
        // Tier-1 valley north piers & wet northern channel banks
        {{4, 0}, {-0.28F, -0.28F}, 0.76F, 0.5F, kMagenta, false},
        {{5, 0}, { 0.28F, -0.28F}, 0.86F, 1.7F, kCyan,    false},
        {{6, 0}, { 0.05F, -0.22F}, 0.96F, 2.9F, kAmber,   false},
        {{7, 0}, {-0.18F, -0.15F}, 1.02F, 4.0F, kViolet,  false},
        {{8, 0}, { 0.14F, -0.20F}, 0.86F, 5.2F, kMint,    false},
        {{9, 0}, {-0.26F, -0.26F}, 0.78F, 0.9F, kCoral,   false},
        {{10, 0}, {0.26F, -0.26F}, 0.76F, 2.1F, kAzure,   false},
        // Lush psychedelic fairy ring UNDER Center Giant Emerald Umbrella {7,3} shadow & west of thin dam wall (VXGI showcase!)
        {{5, 3}, { 0.28F, -0.28F}, 0.68F, 5.6F, kViolet,  false},
        {{7, 2}, { 0.26F, -0.26F}, 0.82F, 0.4F, kAmber,   false},
        {{7, 3}, { 0.30F,  0.26F}, 0.86F, 1.6F, kMagenta, true},
        {{7, 3}, {-0.30F, -0.24F}, 0.76F, 3.4F, kMint,    false},
        {{7, 3}, { 0.26F, -0.28F}, 0.72F, 4.8F, kAmber,   false},
        {{7, 4}, { 0.26F,  0.26F}, 0.78F, 2.8F, kCoral,   false},
        {{8, 2}, {-0.30F, -0.30F}, 0.60F, 3.9F, kCyan,    false},
        {{8, 3}, {-0.32F,  0.04F}, 0.62F, 1.2F, kViolet,  false},
        {{8, 4}, {-0.30F,  0.30F}, 0.60F, 5.0F, kMint,    false},
        // Valley south wet riverbank (vivid colored SSR reflections on wet stone!)
        {{4, 7}, {-0.12F,  0.18F}, 0.92F, 0.7F, kViolet,  false},
        {{6, 7}, { 0.26F,  0.24F}, 0.88F, 1.8F, kMint,    false},
        {{7, 7}, {-0.10F,  0.22F}, 0.88F, 3.0F, kMagenta, false},
        {{8, 7}, { 0.26F,  0.24F}, 0.84F, 4.1F, kAzure,   false},
        {{9, 7}, {-0.12F,  0.18F}, 0.90F, 5.3F, kCoral,   false},
        // Under Giant NE Coral-Berry Umbrella {13,0} shadow & Tier-2 north terrace
        {{11, 0}, {-0.26F, -0.28F}, 0.74F, 1.2F, kCyan,    false},
        {{12, 0}, { 0.26F, -0.26F}, 0.84F, 2.5F, kMint,    false},
        {{13, 0}, {-0.28F,  0.26F}, 0.76F, 4.3F, kAmber,   false},
        {{14, 0}, {-0.18F,  0.24F}, 0.78F, 1.9F, kAzure,   false},
        {{14, 1}, { 0.28F, -0.28F}, 0.70F, 3.7F, kMagenta, false},
        // Under Giant SE Royal Plum Umbrella {14,6} shadow & Tier-2 south terrace
        {{11, 7}, {-0.26F,  0.26F}, 0.80F, 4.8F, kCoral,   false},
        {{12, 7}, { 0.24F,  0.26F}, 0.82F, 0.6F, kViolet,  false},
        {{14, 6}, {-0.28F, -0.26F}, 0.76F, 2.9F, kCyan,    false},
        {{15, 7}, { 0.10F,  0.10F}, 0.96F, 2.2F, kAmber,   false},
    }};
    for (const auto& c : kClusters) {
        props.push_back({FungiKind::Cluster, c.cell, c.off, c.sc, c.yaw, c.tint, c.light});
    }
    return props;
}

} // namespace

// 8 high-contrast default pair colors (Pair A..H). Kept in float form so every
// rendering subsystem consumes the exact same values with no hex conversion drift.
glm::vec3 DefaultPortalColor(int pairId) {
    // #2BBCE8 电光青 / #B65CFF 霓虹紫 / #F29938 琥珀橙 / #32D980 翡翠绿
    // #F2485B 绯红   / #FFD447 鎏金黄 / #4D7CFF 钴蓝   / #FF6BB5 樱花粉
    static constexpr std::array<glm::vec3, kMaxPortalPairs> kPalette{{
        {0.1686F, 0.7373F, 0.9098F},
        {0.7137F, 0.3608F, 1.0000F},
        {0.9490F, 0.6000F, 0.2196F},
        {0.1961F, 0.8510F, 0.5020F},
        {0.9490F, 0.2824F, 0.3569F},
        {1.0000F, 0.8314F, 0.2784F},
        {0.3020F, 0.4863F, 1.0000F},
        {1.0000F, 0.4196F, 0.7098F},
    }};
    const int index = std::clamp(pairId, 0, kMaxPortalPairs - 1);
    return kPalette[static_cast<std::size_t>(index)];
}

bool LevelConfig::HasPlayableSpawn() const {
    if (!groundSpawns.empty() || !airSpawns.empty()) return true;
    for (const auto& ev : spawnEvents) {
        if (ev.spawnType == SpawnSourceType::Airdrop) return true;
    }
    for (const auto& wave : waves) {
        for (const auto& group : wave.groups) {
            if (group.spawnType == SpawnSourceType::Airdrop) return true;
        }
    }
    return false;
}

std::vector<TileCoord> LevelConfig::EffectiveGroundSpawns() const {
    return groundSpawns;
}

float NormalizeDegrees(float degrees) {
    float d = std::fmod(degrees, 360.0F);
    if (d < 0.0F) d += 360.0F;
    if (std::abs(d - 360.0F) < 1e-4F || std::abs(d) < 1e-4F) d = 0.0F;
    return d;
}

float FungiPropSpec::YawDegrees() const {
    return NormalizeDegrees(glm::degrees(yawRad));
}

void FungiPropSpec::SetYawDegrees(float degrees) {
    yawRad = glm::radians(NormalizeDegrees(degrees));
}

int LevelConfig::TotalEnemyCount() const {
    const auto source = SelectTimeline();
    if (source == TimelineSource::Structured) {
        int total = 0;
        for (const auto& wave : waves) {
            total += wave.EnemyCount();
        }
        return total;
    }
    if (source == TimelineSource::Flat) {
        int total = 0;
        for (const auto& ev : spawnEvents) {
            total += std::max(1, ev.count);
        }
        return total;
    }
    return id == LevelId::Classic || id == LevelId::FungiOldDam ? 30 : 0;
}

int LevelConfig::WaveEnemyCount() const {
    const auto source = SelectTimeline();
    if (source == TimelineSource::Empty) return 0;
    if (source == TimelineSource::Flat) return TotalEnemyCount();
    int total = 0;
    for (const auto& wave : waves) {
        total += wave.EnemyCount();
    }
    return total;
}

int Wave::EnemyCount() const {
    int total = 0;
    for (const auto& group : groups) {
        total += std::max(1, group.count);
    }
    return total;
}

namespace {
// Preserve the old spelling only while it would recreate the actual scheduled wave.
bool MatchesFlatTimeline(const std::vector<Wave>& waves, const std::vector<SpawnEvent>& events) {
    if (events.empty() || waves.size() != 1) return false;
    const auto& wave = waves.front();
    const auto& t = wave.trigger;
    if (wave.name != "第 1 波" || t.type != WaveTriggerType::AfterTime || t.delaySeconds != 0 ||
        t.maxWaitSeconds != 0 || t.remainingThreshold != 0 || t.obstacleCell != kInvalidCell ||
        wave.groups.size() != events.size()) return false;
    for (std::size_t i = 0; i < wave.groups.size(); ++i) {
        const auto& g = wave.groups[i];
        const auto& e = events[i];
        if (g.offsetSeconds != e.spawnTime || g.count != e.count || g.intervalSeconds != e.interval ||
            g.enemyTemplateId != e.templateIndex || g.spawnType != e.spawnType || g.spawnIndex != e.spawnIndex ||
            g.dropCell != e.dropCell || g.pathMode != e.pathMode || g.targetGoalIndex != e.targetGoalIndex ||
            g.isKeyTarget || g.moveActivationTime != -1 || g.attackActivationTime != -1 ||
            g.abilityActivationTime != -1 || g.unloadCell != kInvalidCell ||
            g.waypoints.size() != e.waypoints.size()) return false;
        for (std::size_t j = 0; j < g.waypoints.size(); ++j) {
            if (g.waypoints[j].cell != e.waypoints[j].cell ||
                g.waypoints[j].waitSeconds != e.waypoints[j].waitSeconds) return false;
        }
    }
    return true;
}

} // namespace

TimelineSource LevelConfig::SelectTimeline() const {
    const auto flat = spawnEvents.empty() ? TimelineSource::Empty : TimelineSource::Flat;
    const auto structured = waves.empty() ? TimelineSource::Empty : TimelineSource::Structured;
    if (MatchesFlatTimeline(waves, spawnEvents)) return flat;
    if (!originalSpawnEvents) return waves.empty() ? flat : structured;
    if (MatchesFlatTimeline(waves, *originalSpawnEvents)) return flat;
    if (waves.empty() && spawnEvents.empty()) return TimelineSource::Empty;
    LevelConfig original;
    original.spawnEvents = *originalSpawnEvents;
    if (!MatchesFlatTimeline(BuildEffectiveWaves(original), spawnEvents))
        throw std::invalid_argument("conflicting changes to spawnEvents and waves");
    return structured;
}

void LevelConfig::NormalizeTimeline() {
    const auto source = SelectTimeline();
    if (source == TimelineSource::Flat) waves = BuildEffectiveWaves(*this);
    if (source == TimelineSource::Empty) waves.clear();
    spawnEvents.clear();
    originalSpawnEvents.reset();
}

bool TryRemoveEnemyTemplate(LevelConfig& cfg, int index, std::string* errorOut) {
    const auto reject = [&](const char* reason) {
        if (errorOut) *errorOut = reason;
        return false;
    };
    if (index < 0 || index >= static_cast<int>(cfg.enemyTemplates.size()))
        return reject("模板索引无效");
    try { (void)cfg.SelectTimeline(); }
    catch (const std::invalid_argument& e) { return reject(e.what()); }
    for (const auto& wave : cfg.waves)
        for (const auto& group : wave.groups)
            if (group.enemyTemplateId == index) return reject("波组仍在使用该模板");
    for (const auto& event : cfg.spawnEvents)
        if (event.templateIndex == index) return reject("刷怪事件仍在使用该模板");
    for (int i = 0; i < static_cast<int>(cfg.enemyTemplates.size()); ++i)
        if (i != index && cfg.enemyTemplates[i].splitTemplateIndex == index)
            return reject("分裂子体仍在使用该模板");

    // Rebase both views and their immutable reference together.
    auto rebase = [index](auto& events) {
        for (auto& event : events) if (event.templateIndex > index) --event.templateIndex;
    };
    if (cfg.originalSpawnEvents) {
        auto base = std::make_shared<std::vector<SpawnEvent>>(*cfg.originalSpawnEvents);
        rebase(*base);
        cfg.originalSpawnEvents = std::move(base);
    }
    rebase(cfg.spawnEvents);
    for (auto& wave : cfg.waves)
        for (auto& group : wave.groups)
            if (group.enemyTemplateId > index) --group.enemyTemplateId;
    cfg.enemyTemplates.erase(cfg.enemyTemplates.begin() + index);
    for (auto& tpl : cfg.enemyTemplates)
        if (tpl.splitTemplateIndex > index) --tpl.splitTemplateIndex;
    if (errorOut) errorOut->clear();
    return true;
}

std::vector<Wave> BuildEffectiveWaves(const LevelConfig& config) {
    const auto source = config.SelectTimeline();
    if (source == TimelineSource::Empty) return {};
    if (source == TimelineSource::Structured) {
        return config.waves;
    }
    if (config.spawnEvents.empty()) {
        return {};
    }
    // Legacy flat timeline -> one structured wave whose group offsets are the
    // original absolute spawn times, preserving the exact spawn order/timing.
    Wave wave;
    wave.name = "第 1 波";
    wave.trigger.type = WaveTriggerType::AfterTime;
    wave.trigger.delaySeconds = 0.0F;
    wave.trigger.maxWaitSeconds = 0.0F;
    wave.groups.reserve(config.spawnEvents.size());
    for (const auto& event : config.spawnEvents) {
        WaveSpawnGroup group;
        group.offsetSeconds = event.spawnTime;
        group.count = event.count;
        group.intervalSeconds = event.interval;
        group.enemyTemplateId = event.templateIndex;
        group.spawnType = event.spawnType;
        group.spawnIndex = event.spawnIndex;
        group.dropCell = event.dropCell;
        group.pathMode = event.pathMode;
        group.targetGoalIndex = event.targetGoalIndex;
        group.waypoints = event.waypoints;
        group.isKeyTarget = false;
        wave.groups.push_back(std::move(group));
    }
    return {std::move(wave)};
}

EnemyIconKind ResolveEnemyIcon(const EnemyTemplate& tpl) {
    if (tpl.iconKind != EnemyIconKind::Auto) {
        return tpl.iconKind;
    }
    if (tpl.isFlying) {
        return EnemyIconKind::Flying;
    }
    if (tpl.visualVariant == EnemyVisualVariant::FurMonster ||
        tpl.visualVariant == EnemyVisualVariant::PinkSheep) {
        return EnemyIconKind::Heavy;
    }
    return EnemyIconKind::Infantry;
}

const char* EnemyIconKindKey(EnemyIconKind kind) {
    switch (kind) {
        case EnemyIconKind::Auto: return "auto";
        case EnemyIconKind::Infantry: return "infantry";
        case EnemyIconKind::Heavy: return "heavy";
        case EnemyIconKind::Flying: return "flying";
        case EnemyIconKind::Caster: return "caster";
        case EnemyIconKind::Elite: return "elite";
    }
    return "auto";
}

const char* EnemyTierKey(EnemyTier tier) {
    switch (tier) {
        case EnemyTier::Normal: return "normal";
        case EnemyTier::Elite: return "elite";
        case EnemyTier::Boss: return "boss";
    }
    return "normal";
}

const char* EnemyIconGlyph(EnemyIconKind kind) {
    switch (kind) {
        case EnemyIconKind::Flying: return "\u25C7"; // ◇
        case EnemyIconKind::Heavy: return "\u25B2";  // ▲
        case EnemyIconKind::Caster: return "\u25CB"; // ○
        case EnemyIconKind::Elite: return "\u25C6";  // ◆
        case EnemyIconKind::Infantry: return "\u25CF"; // ●
        case EnemyIconKind::Auto: break;
    }
    return "\u25CF";
}

const char* EnemyIconLabel(EnemyIconKind kind) {
    switch (kind) {
        case EnemyIconKind::Auto: return "自动";
        case EnemyIconKind::Infantry: return "步兵";
        case EnemyIconKind::Heavy: return "重装";
        case EnemyIconKind::Flying: return "飞行";
        case EnemyIconKind::Caster: return "法术";
        case EnemyIconKind::Elite: return "精英";
    }
    return "步兵";
}

float LevelConfig::PillarYawAt(std::size_t index) const {
    if (index < pillarYawDegrees.size()) {
        return NormalizeDegrees(pillarYawDegrees[index]);
    }
    return 0.0F;
}

float LevelConfig::PillarYawFor(TileCoord cell) const {
    for (std::size_t i = 0; i < pillarCells.size(); ++i) {
        if (pillarCells[i] == cell) {
            return PillarYawAt(i);
        }
    }
    return 0.0F;
}

void LevelConfig::SyncPillarYaws() {
    if (pillarYawDegrees.size() < pillarCells.size()) {
        pillarYawDegrees.resize(pillarCells.size(), 0.0F);
    } else if (pillarYawDegrees.size() > pillarCells.size()) {
        pillarYawDegrees.resize(pillarCells.size());
    }
}

bool LevelConfig::AddPillar(TileCoord cell, float yawDegrees) {
    if (std::find(pillarCells.begin(), pillarCells.end(), cell) != pillarCells.end()) {
        return false;
    }
    SyncPillarYaws();
    pillarCells.push_back(cell);
    pillarYawDegrees.push_back(NormalizeDegrees(yawDegrees));
    return true;
}

bool LevelConfig::RemovePillar(TileCoord cell) {
    SyncPillarYaws();
    bool removed = false;
    for (std::size_t i = pillarCells.size(); i-- > 0;) {
        if (pillarCells[i] == cell) {
            pillarCells.erase(pillarCells.begin() + static_cast<std::ptrdiff_t>(i));
            pillarYawDegrees.erase(pillarYawDegrees.begin() + static_cast<std::ptrdiff_t>(i));
            removed = true;
        }
    }
    return removed;
}

bool LevelConfig::RotatePillar(TileCoord cell, float deltaDegrees) {
    SyncPillarYaws();
    bool rotated = false;
    for (std::size_t i = 0; i < pillarCells.size(); ++i) {
        if (pillarCells[i] == cell) {
            pillarYawDegrees[i] = NormalizeDegrees(pillarYawDegrees[i] + deltaDegrees);
            rotated = true;
        }
    }
    return rotated;
}

std::vector<TileCoord> LevelConfig::EffectiveGoals() const {
    return goals;
}

void SyncLevelSpawnsAndGoals(LevelData& level) {
    auto& cfg = level.config;
    const auto& grid = level.grid;
    cfg.SyncPillarYaws();
    auto removeInvalidMarkers = [&](std::vector<TileCoord>& list, auto acceptsKind) {
        list.erase(std::remove_if(list.begin(), list.end(), [&](TileCoord c) {
            return !grid.Contains(c) || !acceptsKind(grid.At(c).kind);
        }), list.end());
    };
    removeInvalidMarkers(cfg.groundSpawns, CanPlaceGroundSpawn);
    removeInvalidMarkers(cfg.goals, CanPlaceGoal);

    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            const TileCoord cell{x, z};
            const auto kind = grid.At(cell).kind;
            if (kind == TileKind::Start &&
                std::find(cfg.groundSpawns.begin(), cfg.groundSpawns.end(), cell) == cfg.groundSpawns.end()) {
                cfg.groundSpawns.push_back(cell);
            } else if (kind == TileKind::Goal &&
                       std::find(cfg.goals.begin(), cfg.goals.end(), cell) == cfg.goals.end()) {
                cfg.goals.push_back(cell);
            }
        }
    }
    cfg.airSpawns.erase(std::remove_if(cfg.airSpawns.begin(), cfg.airSpawns.end(), [&](TileCoord c) {
        return !grid.Contains(c) || std::find(cfg.goals.begin(), cfg.goals.end(), c) != cfg.goals.end();
    }), cfg.airSpawns.end());
    cfg.entryCell = !cfg.groundSpawns.empty() ? cfg.groundSpawns.front()
                  : (!cfg.airSpawns.empty() ? cfg.airSpawns.front() : kInvalidCell);
    cfg.goalCell = !cfg.goals.empty() ? cfg.goals.front() : kInvalidCell;
}

bool RemoveEditorPillar(LevelData& level, TileCoord cell) {
    if (!level.grid.Contains(cell) || !level.config.RemovePillar(cell)) return false;
    auto tile = level.grid.At(cell);
    // Built-in pillars use an obstacle tile as their footprint. Removing the prop
    // leaves ordinary solid ground at the same elevation.
    if (tile.kind == TileKind::Obstacle) {
        tile.kind = TileKind::Ground;
        level.grid.SetTile(cell, tile);
    }
    return true;
}

LevelAtmosphere MakeAtmospherePreset(AtmospherePreset preset) {
    switch (preset) {
        case AtmospherePreset::ClearDaylight:
            return {58.0F, 128.0F, EnvironmentState::Normal, false, true, 0.045F, preset};
        case AtmospherePreset::NeonRainNight:
            return {6.0F, 208.0F, EnvironmentState::Normal, false, true, 0.70F, preset};
        case AtmospherePreset::TidalDam:
            return {24.0F, 242.0F, EnvironmentState::Tide, true, true, 0.26F, preset, 0.24F};
        case AtmospherePreset::FrozenTundra:
            return {33.0F, 145.0F, EnvironmentState::Normal, false, true, 0.29F, preset};
        case AtmospherePreset::DuskRuins:
            return {7.5F, 248.0F, EnvironmentState::Normal, false, true, 0.22F, preset};
        case AtmospherePreset::Legacy: return {};
    }
    return {};
}

bool SupportsDecoration(TileKind kind) {
    return kind != TileKind::Void && kind != TileKind::Pit;
}

bool RemoveDecorations(LevelConfig& config, TileCoord cell) {
    const auto erase = [cell](auto& items) {
        const auto first = std::remove_if(items.begin(), items.end(), [cell](const auto& item) {
            return item.cell == cell;
        });
        const bool changed = first != items.end();
        items.erase(first, items.end());
        return changed;
    };
    const bool props = erase(config.sceneProps);
    return erase(config.surfaceDecals) || props;
}

SmartDeleteResult SmartDeleteCells(LevelData& level, const std::vector<TileCoord>& cells) {
    SmartDeleteResult result;
    auto& cfg = level.config;
    auto& grid = level.grid;

    for (const auto cell : cells) {
        if (!grid.Contains(cell)) continue;
        result.clearedObjects |= RemoveEditorPillar(level, cell);
        const auto rocksBefore = cfg.breachableRocks.size();
        cfg.breachableRocks.erase(std::remove_if(cfg.breachableRocks.begin(), cfg.breachableRocks.end(),
            [cell](const auto& rock) { return rock.cell == cell; }), cfg.breachableRocks.end());
        result.clearedObjects |= rocksBefore != cfg.breachableRocks.size();

        const auto fBefore = cfg.fungiProps.size();
        cfg.fungiProps.erase(std::remove_if(cfg.fungiProps.begin(), cfg.fungiProps.end(),
            [&](const FungiPropSpec& p) { return p.cell == cell; }), cfg.fungiProps.end());
        result.clearedObjects |= (cfg.fungiProps.size() != fBefore);
        result.clearedObjects |= RemoveDecorations(cfg, cell);

        for (auto& spring : cfg.springCells) {
            if (spring == cell) {
                spring = kInvalidCell;
                result.clearedObjects = true;
            }
        }
        if (cfg.springCells[0] == kInvalidCell) std::swap(cfg.springCells[0], cfg.springCells[1]);

        const auto portalBefore = cfg.portals.size();
        cfg.portals.erase(std::remove_if(cfg.portals.begin(), cfg.portals.end(),
            [&](const PortalPair& p) { return p.entryCell == cell || p.exitCell == cell; }), cfg.portals.end());
        result.clearedObjects |= (cfg.portals.size() != portalBefore);

        const auto airBefore = cfg.airSpawns.size();
        cfg.airSpawns.erase(std::remove(cfg.airSpawns.begin(), cfg.airSpawns.end(), cell), cfg.airSpawns.end());
        result.clearedObjects |= (cfg.airSpawns.size() != airBefore);

        for (auto* markers : {&cfg.groundSpawns, &cfg.goals}) {
            const auto size = markers->size();
            markers->erase(std::remove(markers->begin(), markers->end(), cell), markers->end());
            result.clearedObjects |= markers->size() != size;
        }

        const auto seedBefore = cfg.resonanceSeeds.size();
        cfg.resonanceSeeds.erase(std::remove(cfg.resonanceSeeds.begin(), cfg.resonanceSeeds.end(), cell),
                                 cfg.resonanceSeeds.end());
        result.clearedObjects |= (cfg.resonanceSeeds.size() != seedBefore);

        Tile tile = grid.At(cell);
        bool tileChanged = false;
        if (tile.effect != TileEffect::None) {
            tile.effect = TileEffect::None;
            tileChanged = true;
        }
        if (tile.boxAllowed) {
            tile.boxAllowed = false;
            tileChanged = true;
        }
        if (tile.kind == TileKind::Start || tile.kind == TileKind::Goal) {
            tile.kind = TileKind::Path;
            tileChanged = true;
        }
        if (tileChanged) {
            grid.SetTile(cell, tile);
            result.clearedObjects = true;
        }
    }

    if (result.clearedObjects) {
        SyncLevelSpawnsAndGoals(level);
        return result;
    }

    for (const auto cell : cells) {
        if (!grid.Contains(cell)) continue;
        if (grid.At(cell).kind != TileKind::Void) {
            grid.SetTile(cell, {TileKind::Void, 0.0F, false, TileEffect::None});
            result.deletedTerrain = true;
        }
    }
    if (result.deletedTerrain) {
        SyncLevelSpawnsAndGoals(level);
    }
    return result;
}

std::vector<EnemyTemplate> DefaultEnemyTemplates() {
    return {
        EnemyTemplate{
            "普通红怪", EnemyVisualVariant::RedMonster, {1.00F, 1.00F, 1.00F},
            1.00F, 4, 1.65F, 1, 1, false, false, 1},
        EnemyTemplate{
            "重装黄毛", EnemyVisualVariant::FurMonster, {1.00F, 1.00F, 1.00F},
            1.15F, 9, 1.15F, 2, 3, true, false, 2},
        EnemyTemplate{
            "高速先锋", EnemyVisualVariant::Lamb, {1.00F, 0.86F, 0.56F},
            0.94F, 3, 2.45F, 1, 1, false, false, 1},
        EnemyTemplate{
            "高空飞行怪", EnemyVisualVariant::RedMonster, {0.42F, 0.92F, 1.00F},
            0.96F, 5, 1.85F, 1, 1, true, true, 1},
    };
}

LevelConfig GetLevelConfig(LevelId id) {
    if (id == LevelId::FungiOldDam) {
        LevelConfig cfg;
        cfg.id = LevelId::FungiOldDam;
        cfg.name = "Fungi Old Dam";
        cfg.displayName = "灰蕈旧水坝";
        cfg.initialCost = 10;
        cfg.initialBaseHp = 50;
        cfg.entryCell = kDamEntryCell;
        cfg.goalCell = kDamGoalCell;
        cfg.groundSpawns = {kDamEntryCell};
        cfg.goals = {kDamGoalCell};
        cfg.pillarCells = {{5, 5}, {9, 2}};
        cfg.pillarYawDegrees = {0.0F, 0.0F};
        cfg.resonanceSeeds = {{9, 5}};
        cfg.springCells = {{{1, 1}, {1, 6}}};
        cfg.fungiProps = BuildFungiOldDamProps();
        cfg.portals = BuildFungiOldDamPortals();
        cfg.defaultAtmosphere = {9.5F, 242.0F, EnvironmentState::Normal, true, true, 0.12F};
        return cfg;
    }
    LevelConfig cfg;
    cfg.id = LevelId::Classic;
    cfg.name = "Classic";
    cfg.displayName = "经典试验场";
    cfg.initialCost = 10;
    cfg.initialBaseHp = 50;
    cfg.entryCell = kEntryCell;
    cfg.goalCell = kGoalCell;
    cfg.groundSpawns = {kEntryCell};
    cfg.goals = {kGoalCell};
    cfg.pillarCells = {kPillarCell};
    cfg.pillarYawDegrees = {0.0F};
    cfg.resonanceSeeds.assign(kResonanceSeeds.begin(), kResonanceSeeds.end());
    cfg.springCells = {{{3, 0}, {12, 0}}};
    return cfg;
}

MapGrid CreateLevelMap() {
    return CreateClassicMap();
}

MapGrid CreateLevelMap(LevelId id) {
    return id == LevelId::FungiOldDam ? CreateFungiOldDamMap() : CreateClassicMap();
}

void LevelConfig::ValidateObstacles(const MapGrid& grid) const {
    const auto scalar = [](float v, float low, float high, const char* name) {
        if (!std::isfinite(v) || v < low || v > high) throw std::invalid_argument(name);
    };
    const auto color = [&](glm::vec3 rgb) {
        for (int i = 0; i < 3; ++i) scalar(rgb[i], 0, 1, "color");
    };
    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            const auto& tile = grid.At({x,z});
            scalar(tile.height, -16, 16, "tile height");
            if (tile.kind < TileKind::Ground || tile.kind > TileKind::NoDeployHighGround ||
                tile.effect < TileEffect::None || tile.effect > TileEffect::Haste)
                throw std::invalid_argument("invalid tile");
        }
    }
    for (const auto yaw : pillarYawDegrees) scalar(yaw, -3600, 3600, "pillar yaw");
    for (const auto& prop : fungiProps) {
        scalar(prop.offsetXZ.x, -1, 1, "offsetX");
        scalar(prop.offsetXZ.y, -1, 1, "offsetZ");
        scalar(prop.scale, 0.001F, 16, "fungi scale");
        scalar(prop.yawRad, -100, 100, "fungi yaw");
        color(prop.color);
    }
    const auto decoration = [&](const auto& item) {
        scalar(item.scale, 0.25F, 2.5F, "decoration scale");
        scalar(item.yawDegrees, -3600, 3600, "decoration yaw");
    };
    for (const auto& item : sceneProps) {
        decoration(item);
        color(item.color);
    }
    for (const auto& item : surfaceDecals) decoration(item);
    for (std::size_t i = 0; i < portals.size(); ++i) {
        const auto& p = portals[i];
        color(p.color);
        if (p.id < 0 || p.id >= kMaxPortalPairs || p.entryCell == p.exitCell ||
            !grid.Contains(p.entryCell) || !grid.Contains(p.exitCell) ||
            !IsGroundWalkable(grid.At(p.entryCell).kind) || !IsGroundWalkable(grid.At(p.exitCell).kind) ||
            p.entryFacing < Facing::North || p.entryFacing > Facing::West ||
            p.exitFacing < Facing::North || p.exitFacing > Facing::West)
            throw std::invalid_argument("invalid portal");
        for (std::size_t j = 0; j < i; ++j) {
            const auto& q = portals[j];
            if (p.id == q.id || p.entryCell == q.entryCell || p.exitCell == q.exitCell ||
                p.entryCell == q.exitCell || p.exitCell == q.entryCell)
                throw std::invalid_argument("duplicate portal endpoint or id");
        }
    }
    const auto contains = [](const auto& cells, TileCoord c) {
        return std::find(cells.begin(), cells.end(), c) != cells.end();
    };
    const auto reserved = [&](TileCoord c) {
        return contains(groundSpawns, c) || contains(airSpawns, c) || contains(goals, c) ||
            std::any_of(portals.begin(), portals.end(), [c](const PortalPair& p) {
                return p.entryCell == c || p.exitCell == c;
            });
    };
    const auto stone = [](TileCoord c) {
        return [c](const BreachableRockSpec& r) { return r.cell == c; };
    };
    if (breachableRocks.size() > static_cast<std::size_t>(grid.CellsX()) * grid.CellsZ())
        throw std::invalid_argument("too many breachableRocks");
    for (const auto& rock : breachableRocks) {
        const auto c = rock.cell;
        if (!grid.Contains(c) || reserved(c) || contains(pillarCells, c) ||
            (grid.At(c).kind != TileKind::Path && grid.At(c).kind != TileKind::NoDeployGround) ||
            rock.maxHp < 1 || rock.maxHp > 9999 ||
            std::count_if(breachableRocks.begin(), breachableRocks.end(), stone(c)) != 1)
            throw std::invalid_argument("invalid or duplicate breachableRock");
    }
    for (const auto& wave : waves) {
        for (const auto& group : wave.groups) {
            if (group.unloadCell != kInvalidCell && !grid.Contains(group.unloadCell))
                throw std::invalid_argument("invalid unloadCell");
            for (const auto& wp : group.waypoints)
                if (!grid.Contains(wp.cell) || grid.At(wp.cell).kind == TileKind::NoDeployHighGround)
                    throw std::invalid_argument("invalid waypoint");
            if (group.spawnType != SpawnSourceType::Airdrop) continue;
            const auto c = group.dropCell;
            if (!grid.Contains(c) || !CanAirdrop(grid.At(c).kind) || contains(pillarCells, c) ||
                std::any_of(breachableRocks.begin(), breachableRocks.end(), stone(c)))
                throw std::invalid_argument("invalid or occupied airdrop cell");
        }
    }
    for (std::size_t i = 0; i < waves.size(); ++i) {
        const auto& trigger = waves[i].trigger;
        if (trigger.type != WaveTriggerType::ObstacleDestroyed) continue;
        const auto c = trigger.obstacleCell;
        if (!i || !grid.Contains(c))
            throw std::invalid_argument("invalid ObstacleDestroyed wave or cell");
        if (contains(pillarCells, c) ||
            std::any_of(breachableRocks.begin(), breachableRocks.end(), stone(c))) continue;
        if (reserved(c) || grid.At(c).kind != TileKind::Path || !grid.At(c).boxAllowed ||
            !(trigger.maxWaitSeconds > 0.0F))
            throw std::invalid_argument("dynamic obstacle requires a box site and maxWaitSeconds");
    }
}
