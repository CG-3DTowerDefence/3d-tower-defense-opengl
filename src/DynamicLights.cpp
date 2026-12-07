#include "DynamicLights.h"

#include "Game.h"
#include "Shader.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace {
constexpr GLuint kLightBufferBinding = 0;
constexpr int kResonanceLightLimit = 24;
}

DynamicLights::DynamicLights() {
    glCreateBuffers(1, &m_buffer);
}

DynamicLights::~DynamicLights() {
    glDeleteBuffers(1, &m_buffer);
}

void DynamicLights::AddPoint(glm::vec3 position, float radius, glm::vec3 color, float intensity) {
    if (intensity > 0.0F) {
        m_lights.push_back({{position, radius}, {color, intensity}, glm::vec4{0.0F}, glm::vec4{0.0F}});
    }
}

void DynamicLights::Update(const Game& game, const LightSettings& settings) {
    m_lights.clear();
    if (settings.enabled) {
        const auto& grid = game.Grid();
        const auto& environment = game.GetEnvironment();
        if (environment.State() == EnvironmentState::Darkness) {
            const auto cell = environment.Beacon();
            const glm::vec3 source = grid.CellCenter(cell) + glm::vec3{0, 1.35F, 0};
            const auto next = game.Routes().Next(cell);
            glm::vec3 aim{0.7F, -1.0F, 0.0F};
            if (next) {
                aim = grid.CellCenter(*next) - source;
            }
            const glm::vec3 color{1.0F, 0.84F, 0.54F};
            m_lights.push_back({{source, 3.5F}, {color, 5.5F},
                                {glm::normalize(aim), 0.62F}, {0.88F, 1.0F, -1.0F, 0.0F}});
        }
        if (settings.towers && settings.towerIntensity > 0.0F) {
            for (const auto& tower : game.Towers()) {
                const auto step = ForwardStep(tower.placement.facing);
                const glm::vec3 forward{step.x, 0, step.z};
                const auto source = game.TowerBase(tower.placement.cell) +
                                    forward * 0.41F + glm::vec3{0, 0.76F, 0};
                const glm::vec3 color{0.73F, 0.87F, 1.0F};
                m_lights.push_back({{source, 5.5F}, {color, settings.towerIntensity},
                                    {glm::normalize(forward + glm::vec3{0, -0.28F, 0}), 0.849F},
                                    {0.940F, 1.0F, 0.0F, 0.0F}});
            }
        }
        if (settings.projectiles) {
            for (const auto& projectile : game.Projectiles()) {
                AddPoint(projectile.position, 2.35F, {1.0F, 0.59F, 0.17F}, settings.projectileIntensity);
            }
        }
        if (settings.resonance) {
            int chosen = 0;
            // Pick at most one active tile per 2 by 2 block, distributed across the field.
            for (int z = 0; z < grid.CellsZ() && chosen < kResonanceLightLimit; z += 2) {
                for (int x = 0; x < grid.CellsX() && chosen < kResonanceLightLimit; x += 2) {
                    for (const TileCoord offset : std::array<TileCoord, 4>{{{0, 0}, {1, 1}, {1, 0}, {0, 1}}}) {
                        const TileCoord cell{x + offset.x, z + offset.z};
                        if (grid.Contains(cell) && game.ResonanceAt(cell).nextSpread &&
                            !game.IsResonanceSuppressed(cell)) {
                            AddPoint(grid.CellCenter(cell) + glm::vec3{0, 0.42F, 0}, 2.25F,
                                     {0.32F, 0.24F, 1.0F}, settings.resonanceIntensity);
                            ++chosen;
                            break;
                        }
                    }
                }
            }
        }
        constexpr std::array<glm::vec3, 4> colors{{{0.35F, 0.65F, 1}, {1, 0.40F, 0.24F},
                                                  {0.67F, 0.36F, 1}, {0.45F, 1, 0.66F}}};
        const int count = std::clamp(settings.extra, 0, LightSettings::kMaxStressLights);
        const int cells = grid.CellsX() * grid.CellsZ();
        for (int i = 0; i < count; ++i) {
            const int index = (i * 37) % cells;
            const auto center = grid.CellCenter({index % grid.CellsX(), index / grid.CellsX()});
            const float phase = environment.AnimationTime() * 0.40F + i * 2.4F;
            AddPoint(center + glm::vec3{0.23F * std::cos(phase), 1.0F, 0.23F * std::sin(phase)},
                     2.8F, colors[i % colors.size()], 1.1F);
        }
    }
}

void DynamicLights::Upload() {
    const auto required = std::max<std::size_t>(1, m_lights.size());
    if (required > m_capacity) {
        m_capacity = std::max(required, m_capacity * 2);
        glNamedBufferData(m_buffer, static_cast<GLsizeiptr>(m_capacity * sizeof(Light)), nullptr, GL_DYNAMIC_DRAW);
    }
    if (!m_lights.empty()) {
        glNamedBufferSubData(m_buffer, 0, static_cast<GLsizeiptr>(m_lights.size() * sizeof(Light)), m_lights.data());
    }
    Bind();
}

void DynamicLights::Bind() const {
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kLightBufferBinding, m_buffer);
}

void DynamicLights::Configure(const Shader& shader) const {
    Bind();
    shader.SetInt("uLightCount", Count());
}
