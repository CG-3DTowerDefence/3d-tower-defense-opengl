#pragma once

#include "RingSsbo.h"

#include "IRenderModule.h"

#include <optional>

#include "Game.h"
#include "RenderPipeline.h"
#include "RenderTargets.h"
#include "Shader.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

// Compute Shader Virtual-Pipe Shallow Water Equations (dynamic sim resolution) + OpenGL 4.5 Quad Patch Mesh.
class WaterFluidSim : public IRenderModule {
public:
    const char* Name() const override { return "WaterFluidSim"; }
    void OnResetHistory() override;
    void OnLevelRebuilt(const Game& game) override;

    static constexpr int kMaxSimWidth = 512;
    static constexpr int kMaxSimHeight = 384;

    WaterFluidSim(const std::filesystem::path& shaderDir, const MapGrid& grid);
    ~WaterFluidSim();

    WaterFluidSim(const WaterFluidSim&) = delete;
    WaterFluidSim& operator=(const WaterFluidSim&) = delete;

    void Reset();
    void RebuildForLevel(const MapGrid& grid, const std::array<TileCoord, 2>& springCells);
    bool Update(const Game& game, const WaterSettings& settings, const TerrainPbrSettings& terrain);
    void DrawPatches() const;

    bool Ready() const { return m_terrainHeight && m_terrainHeight->Id() != 0 && StateTexture() != 0; }
    GLuint TerrainTexture() const { return m_terrainHeight ? m_terrainHeight->Id() : 0; }
    GLuint StateTexture() const { return m_state[m_curr] ? m_state[m_curr]->Id() : 0; }
    GLuint WetnessTexture() const { return m_wetness[m_wetCurr] ? m_wetness[m_wetCurr]->Id() : 0; }
    glm::vec2 GridMin() const { return m_gridMin; }
    glm::vec2 GridSize() const { return m_gridSize; }
    bool ShouldRender() const { return m_hasFluid; }

private:
    struct FluidImpulse {
        glm::vec4 posRadiusStrength;
        glm::vec4 velFoam;
    };

    void ClearFlow();
    void AllocateSimTextures(int simWidth, int simHeight);
    void RebuildPatchMesh(const MapGrid& grid);
    void RefreshTerrainIfNeeded(const Game& game);

    Shader m_fluxShader;
    Shader m_integrateShader;
    Shader m_wetnessShader;
    std::unique_ptr<Texture2D> m_terrainHeight;
    std::array<std::unique_ptr<Texture2D>, 2> m_state;
    std::array<std::unique_ptr<Texture2D>, 2> m_flux;
    std::array<std::unique_ptr<Texture2D>, 2> m_wetness;
    RingSsbo m_impulseBuffer;
    GLuint m_patchVao = 0;
    GLuint m_patchVbo = 0;
    GLsizei m_patchVertexCount = 0;

    int m_simWidth = 0;
    int m_simHeight = 0;
    glm::vec2 m_gridMin{0.0F};
    glm::vec2 m_gridSize{16.0F, 8.0F};
    bool m_hasSpring = false;
    glm::vec2 m_springPosA{10000.0F};
    glm::vec2 m_springPosB{10000.0F};
    std::vector<glm::vec4> m_terrainCpu;
    std::vector<FluidImpulse> m_impulses;
    std::optional<std::uint64_t> m_obstacleHash;
    int m_curr = 0;
    int m_wetCurr = 0;
    float m_previousTime = 0.0F;
    bool m_hasFluid = false;
    bool m_hasWetness = false;
    float m_lowestBed = 0.0F;
    GLuint m_activityBuffer = 0;
    const GLuint* m_activity = nullptr;
    GLsync m_activityFence = nullptr;
};
