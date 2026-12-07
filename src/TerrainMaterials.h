#pragma once

#include <glad/glad.h>

// Pure OpenGL 4.5 Core procedural 4-layer 256x256 seamless tileable terrain PBR texture arrays (Step 13A).
// Layer 0: Weathered Flagstone (Road/Path)
// Layer 1: Lowland Dirt & Gravel (Lowland/Ground/Pit)
// Layer 2: High-Ground Tactical Alloy Deck (High-Ground Build)
// Layer 3: Crystalline Mineral Tile (Originium/Special/Obstacle)
class TerrainMaterials {
public:
    static constexpr int kSize = 256;
    static constexpr int kLayers = 4;
    static constexpr int kMipLevels = 9; // log2(256) + 1

    TerrainMaterials();
    ~TerrainMaterials();

    TerrainMaterials(const TerrainMaterials&) = delete;
    TerrainMaterials& operator=(const TerrainMaterials&) = delete;

    // Binds BaseColor (baseUnit), Normal+Height (baseUnit+1), and AO+Roughness+Metallic (baseUnit+2).
    void Bind(GLuint baseUnit) const;
    static void Unbind(GLuint baseUnit);

    GLuint BaseColorArray() const { return m_baseColorArray; }
    GLuint NormalHeightArray() const { return m_normalHeightArray; }
    GLuint MrArray() const { return m_mrArray; }

private:
    GLuint m_baseColorArray = 0;
    GLuint m_normalHeightArray = 0;
    GLuint m_mrArray = 0;
};
