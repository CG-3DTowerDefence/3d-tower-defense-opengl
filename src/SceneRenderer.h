#pragma once

#include "BeatAnimation.h"
#include "Camera.h"
#include "Deployment.h"
#include "HudRenderer.h"
#include "Mesh.h"
#include "SelectionCorners.h"
#include "Shader.h"
#include "SkinnedMesh.h"
#include "SkinnedModel.h"
#include "WeatherParticles.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

// Draws a read-only snapshot of the simulation with an active GL context.
class SceneRenderer {
public:
    SceneRenderer(const std::filesystem::path& shaderDir, const MapGrid& grid);
    ~SceneRenderer();
    SceneRenderer(const SceneRenderer&) = delete;
    SceneRenderer& operator=(const SceneRenderer&) = delete;
    void Draw(const Game& game, const Camera& camera, const Deployment& deployment,
              std::optional<TileCoord> hoveredCell, const HudLayout& hud, glm::vec2 cursor,
              int windowWidth, int windowHeight, int framebufferHeight, bool showFields,
              const BeatFrame& beat);

private:
    void DrawMesh(const Mesh& mesh, const glm::mat4& model, const glm::vec4& tint) const;
    void DrawBox(const glm::vec3& center, const glm::vec3& size, const glm::vec4& color) const;
    void DrawCrate(glm::vec3 base, float alpha) const;
    void DrawTower(const glm::mat4& model, TowerPreset preset, float alpha,
                   float brightness = 1.0F) const;
    void DrawTerrain(const Game& game) const;
    void DrawResonance(const Game& game) const;
    void DrawPad(glm::vec3 top, float alpha) const;
    void DrawWater(const Environment& environment, const Camera& camera,
                   const glm::mat4& viewProjection) const;
    void DrawIceShells(const Game& game, const BeatFrame& beat) const;
    void DrawWindField(const Environment& environment, const MapGrid& grid) const;
    void DrawRoutes(const Game& game) const;
    void DrawObjectPreview(const Game& game, const Deployment& deployment,
                           std::optional<TileCoord> hovered) const;
    void DrawTileOverlay(const glm::vec3& top, float width, const glm::vec4& color) const;
    void DrawDeployment(const Game& game, const Deployment& deployment,
                        std::optional<TileCoord> hoveredCell) const;
    void DrawInspection(const Game& game, TileCoord cell) const;
    void DrawSelection(const Game& game, const Deployment& deployment,
                       const glm::mat4& viewProjection, const BeatFrame& beat) const;
    void DrawHealthBars(const Game& game, const glm::mat4& view, const BeatFrame& beat) const;
    void DrawStatusBar(const glm::mat3& cameraAxes, glm::vec3 anchor, float fraction,
                       const glm::vec4& color) const;
    void DrawEnemyModel(const Game& game, const Game::Enemy& enemy, const BeatFrame& beat);
    bool HasSkinnedEnemy() const {
        return m_monsterMesh != nullptr || m_furMesh != nullptr;
    }
    bool UsesFurModel(const Game::Enemy& enemy) const;

    Shader m_shader;
    Shader m_skinnedShader;
    Shader m_waterShader;
    std::unique_ptr<SkinnedModel> m_monsterModel;
    std::unique_ptr<SkinnedMesh> m_monsterMesh;
    std::vector<glm::mat4> m_monsterJoints;
    int m_idleClip = -1;
    int m_walkClip = -1;
    int m_attackClip = -1;
    std::unique_ptr<SkinnedModel> m_furModel;
    std::unique_ptr<SkinnedMesh> m_furMesh;
    std::vector<glm::mat4> m_furJoints;
    int m_furIdleClip = -1;
    int m_furWalkClip = -1;
    int m_furAttackClip = -1;
    Mesh m_map;
    Mesh m_floorMarkers;
    Mesh m_cube;
    Mesh m_quad;
    Mesh m_water;
    Mesh m_iceShell;
    Mesh m_windArrow;
    WeatherParticles m_particles;
    SelectionCorners m_selection;
    HudRenderer m_hud;
    GLuint m_terrainTexture = 0;
    glm::vec3 m_gridTransform{};
    std::vector<glm::vec2> m_terrainData;
};
