#include "WaterFluidSim.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr GLuint kImpulseBinding = 3;
constexpr std::size_t kMaxImpulses = 64;

std::uint64_t ComputeObstacleHash(const Game& game) {
    std::uint64_t hash = 14695981039346656037ULL;
    auto mix = [&](std::uint64_t v) {
        hash ^= v;
        hash *= 1099511628211ULL;
    };
    mix(static_cast<std::uint64_t>(game.Boxes().size()));
    for (const auto& cell : game.Boxes()) {
        mix(static_cast<std::uint64_t>((cell.x + 32) * 1024 + (cell.z + 32)));
    }
    mix(static_cast<std::uint64_t>(game.Pillars().size()));
    for (const auto& pillar : game.Pillars()) {
        if (!pillar.collapsed) {
            mix(static_cast<std::uint64_t>((pillar.cell.x + 32) * 1024 + (pillar.cell.z + 32)));
        }
    }
    return hash;
}

} // namespace

WaterFluidSim::WaterFluidSim(const std::filesystem::path& shaderDir, const MapGrid& grid)
    : m_fluxShader(shaderDir / "swe_flux.comp"),
      m_integrateShader(shaderDir / "swe_integrate.comp"),
      m_wetnessShader(shaderDir / "swe_wetness.comp"),
      m_gridMin(grid.Min().x, grid.Min().z),
      m_gridSize(grid.Max().x - grid.Min().x, grid.Max().z - grid.Min().z) {
    // Pick two real high-ground tiles (left and right halves) for the High-Ground Spring demo.
    bool foundA = false;
    bool foundB = false;
    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            const TileCoord cell{x, z};
            if (grid.At(cell).height >= 0.70F) {
                const glm::vec3 c = grid.CellCenter(cell);
                if (!foundA && x < grid.CellsX() / 2) {
                    m_springPosA = {c.x, c.z};
                    foundA = true;
                } else if (!foundB && x >= grid.CellsX() / 2) {
                    m_springPosB = {c.x, c.z};
                    foundB = true;
                }
            }
        }
    }

    glCreateVertexArrays(1, &m_patchVao);
    glCreateBuffers(1, &m_patchVbo);
    glCreateBuffers(1, &m_patchEbo);
    glVertexArrayVertexBuffer(m_patchVao, 0, m_patchVbo, 0, sizeof(glm::vec3));
    glVertexArrayElementBuffer(m_patchVao, m_patchEbo);
    glVertexArrayAttribFormat(m_patchVao, 0, 3, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribBinding(m_patchVao, 0, 0);
    glEnableVertexArrayAttrib(m_patchVao, 0);

    AllocateSimTextures(std::min(grid.CellsX() * 16, kMaxSimWidth),
                        std::min(grid.CellsZ() * 16, kMaxSimHeight));
    RebuildPatchMesh(grid);
    Reset();
}

void WaterFluidSim::AllocateSimTextures(int simWidth, int simHeight) {
    simWidth = std::clamp(simWidth, 64, kMaxSimWidth);
    simHeight = std::clamp(simHeight, 64, kMaxSimHeight);
    if (m_terrainHeight && simWidth == m_simWidth && simHeight == m_simHeight) {
        return;
    }
    m_simWidth = simWidth;
    m_simHeight = simHeight;
    m_terrainHeight = std::make_unique<Texture2D>(m_simWidth, m_simHeight, GL_RGBA32F, GL_LINEAR);
    for (int i = 0; i < 2; ++i) {
        m_state[i] = std::make_unique<Texture2D>(m_simWidth, m_simHeight, GL_RGBA32F, GL_LINEAR);
        m_flux[i] = std::make_unique<Texture2D>(m_simWidth, m_simHeight, GL_RGBA32F, GL_NEAREST);
        m_wetness[i] = std::make_unique<Texture2D>(m_simWidth, m_simHeight, GL_R16F, GL_LINEAR);
    }
    m_terrainCpu.assign(static_cast<std::size_t>(m_simWidth) * m_simHeight, glm::vec4{0.0F});
}

void WaterFluidSim::RebuildPatchMesh(const MapGrid& grid) {
    const int patchCols = std::clamp(grid.CellsX() * 2, 16, 64);
    const int patchRows = std::clamp(grid.CellsZ() * 2, 16, 48);
    std::vector<glm::vec3> vertices;
    vertices.reserve(static_cast<std::size_t>(patchCols + 1) * (patchRows + 1));
    for (int r = 0; r <= patchRows; ++r) {
        const float tz = static_cast<float>(r) / static_cast<float>(patchRows);
        const float z = m_gridMin.y + tz * m_gridSize.y;
        for (int c = 0; c <= patchCols; ++c) {
            const float tx = static_cast<float>(c) / static_cast<float>(patchCols);
            const float x = m_gridMin.x + tx * m_gridSize.x;
            vertices.emplace_back(x, 0.0F, z);
        }
    }
    std::vector<std::uint32_t> indices;
    indices.reserve(static_cast<std::size_t>(patchCols) * patchRows * 4);
    const std::uint32_t stride = static_cast<std::uint32_t>(patchCols + 1);
    for (int r = 0; r < patchRows; ++r) {
        for (int c = 0; c < patchCols; ++c) {
            const std::uint32_t i0 = static_cast<std::uint32_t>(r) * stride + static_cast<std::uint32_t>(c);
            const std::uint32_t i1 = i0 + 1;
            const std::uint32_t i2 = i0 + stride + 1;
            const std::uint32_t i3 = i0 + stride;
            indices.insert(indices.end(), {i0, i1, i2, i3});
        }
    }
    m_patchIndexCount = static_cast<GLsizei>(indices.size());
    glNamedBufferData(m_patchVbo, static_cast<GLsizeiptr>(vertices.size() * sizeof(glm::vec3)),
                      vertices.data(), GL_STATIC_DRAW);
    glNamedBufferData(m_patchEbo, static_cast<GLsizeiptr>(indices.size() * sizeof(std::uint32_t)),
                      indices.data(), GL_STATIC_DRAW);
}

WaterFluidSim::~WaterFluidSim() {
    glDeleteBuffers(1, &m_patchEbo);
    glDeleteBuffers(1, &m_patchVbo);
    glDeleteVertexArrays(1, &m_patchVao);
}

void WaterFluidSim::Reset() {
    if (!Ready()) return;
    glMemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT);
    constexpr float zero[4]{0.0F, 0.0F, 0.0F, 0.0F};
    for (int i = 0; i < 2; ++i) {
        glClearTexImage(m_state[i]->Id(), 0, GL_RGBA, GL_FLOAT, zero);
        glClearTexImage(m_flux[i]->Id(), 0, GL_RGBA, GL_FLOAT, zero);
        glClearTexImage(m_wetness[i]->Id(), 0, GL_RED, GL_FLOAT, zero);
    }
    m_curr = 0;
    m_wetCurr = 0;
    m_hasFluid = false;
}

void WaterFluidSim::OnResetHistory() {
    Reset();
    m_previousTime = -1.0F;
    m_obstacleHash.reset();
}

void WaterFluidSim::OnLevelRebuilt(const Game& game) {
    auto springs = game.Level().springCells;
    const auto& grid = game.Grid();
    if (game.Level().defaultAtmosphere.preset == AtmospherePreset::TidalDam &&
        !grid.Contains(springs[0]) && !grid.Contains(springs[1])) {
        float highest = 0.0F;
        for (int z = 0; z < grid.CellsZ(); ++z) {
            for (int x = 0; x < grid.CellsX(); ++x) {
                const TileCoord cell{x, z};
                const auto& tile = grid.At(cell);
                if (SupportsDecoration(tile.kind) && tile.height > highest) {
                    springs[0] = cell;
                    highest = tile.height;
                }
            }
        }
    }
    RebuildForLevel(grid, springs);
    RefreshTerrainIfNeeded(game);
}

void WaterFluidSim::RebuildForLevel(const MapGrid& grid, const std::array<TileCoord, 2>& springCells) {
    m_gridMin = {grid.Min().x, grid.Min().z};
    m_gridSize = {grid.Max().x - grid.Min().x, grid.Max().z - grid.Min().z};
    AllocateSimTextures(std::min(grid.CellsX() * 16, kMaxSimWidth),
                        std::min(grid.CellsZ() * 16, kMaxSimHeight));
    RebuildPatchMesh(grid);
    Reset();
    const auto position = [&](TileCoord cell) {
        if (!grid.Contains(cell)) return glm::vec2{10000.0F};
        const auto center = grid.CellCenter(cell);
        return glm::vec2{center.x, center.z};
    };
    m_springPosA = position(springCells[0]);
    m_springPosB = position(springCells[1]);
    m_obstacleHash.reset();
}

void WaterFluidSim::RefreshTerrainIfNeeded(const Game& game) {
    const std::uint64_t hash = ComputeObstacleHash(game);
    if (hash == m_obstacleHash) {
        return;
    }
    m_obstacleHash = hash;
    const auto& grid = game.Grid();

    for (int y = 0; y < m_simHeight; ++y) {
        const float wz = m_gridMin.y + (static_cast<float>(y) + 0.5F) / static_cast<float>(m_simHeight) * m_gridSize.y;
        const int cz = std::clamp(static_cast<int>(std::floor((wz - m_gridMin.y) / grid.TileSize())),
                                  0, grid.CellsZ() - 1);
        for (int x = 0; x < m_simWidth; ++x) {
            const float wx = m_gridMin.x + (static_cast<float>(x) + 0.5F) / static_cast<float>(m_simWidth) * m_gridSize.x;
            const int cx = std::clamp(static_cast<int>(std::floor((wx - m_gridMin.x) / grid.TileSize())),
                                      0, grid.CellsX() - 1);
            const Tile& tile = grid.At({cx, cz});
            const float bedHeight = tile.kind == TileKind::Void ? MapGrid::kPitDepth : tile.height;
            float obstacleMask = 0.0F;
            float pitMask = 0.0F;
            if (tile.kind == TileKind::Void) {
                pitMask = 1.0F;
            } else if (tile.kind == TileKind::Pit) {
                const float insetX = 2.0F * (m_gridSize.x / static_cast<float>(m_simWidth));
                const float insetZ = 2.0F * (m_gridSize.y / static_cast<float>(m_simHeight));
                auto isPitAt = [&](float px, float pz) {
                    const int tx = std::clamp(static_cast<int>(std::floor((px - m_gridMin.x) / grid.TileSize())),
                                              0, grid.CellsX() - 1);
                    const int tz = std::clamp(static_cast<int>(std::floor((pz - m_gridMin.y) / grid.TileSize())),
                                              0, grid.CellsZ() - 1);
                    const TileKind k = grid.At({tx, tz}).kind;
                    return k == TileKind::Pit || k == TileKind::Void;
                };
                if (isPitAt(wx - insetX, wz) && isPitAt(wx + insetX, wz) &&
                    isPitAt(wx, wz - insetZ) && isPitAt(wx, wz + insetZ)) {
                    pitMask = 1.0F;
                }
            }

            // Block flow around route boxes and standing pillars via ObstacleMask (G) only.
            for (const auto& boxCell : game.Boxes()) {
                const glm::vec3 bc = grid.CellCenter(boxCell);
                if (std::abs(wx - bc.x) <= Game::kBoxHalfWidth + 0.03F &&
                    std::abs(wz - bc.z) <= Game::kBoxHalfWidth + 0.03F) {
                    obstacleMask = 1.0F;
                    break;
                }
            }
            if (obstacleMask < 0.5F) {
                for (const auto& pillar : game.Pillars()) {
                    if (pillar.collapsed) {
                        continue;
                    }
                    const glm::vec3 pc = grid.CellCenter(pillar.cell);
                    const float dx = wx - pc.x;
                    const float dz = wz - pc.z;
                    constexpr float r = 0.25F;
                    if (dx * dx + dz * dz <= r * r) {
                        obstacleMask = 1.0F;
                        break;
                    }
                }
            }
            m_terrainCpu[static_cast<std::size_t>(y) * m_simWidth + x] =
                glm::vec4{bedHeight, obstacleMask, pitMask, 0.0F};
        }
    }
    glTextureSubImage2D(m_terrainHeight->Id(), 0, 0, 0, m_simWidth, m_simHeight,
                        GL_RGBA, GL_FLOAT, m_terrainCpu.data());
}

bool WaterFluidSim::ShouldRender(const Environment& env, const WaterSettings& settings) const {
    return m_hasFluid || settings.highGroundSpring ||
           (env.State() == EnvironmentState::Tide &&
            env.WaterHeight() + Environment::kMaxWaveHeight > 0.0F);
}

void WaterFluidSim::Update(const Game& game, const WaterSettings& settings, const TerrainPbrSettings& terrain) {
    RefreshTerrainIfNeeded(game);

    const auto& env = game.GetEnvironment();
    const float now = env.AnimationTime();
    if (now < m_previousTime) {
        Reset();
    }
    const float delta = m_previousTime < 0.0F ? 0.0F : std::clamp(now - m_previousTime, 0.0F, 0.05F);
    m_previousTime = now;

    const bool tideActive = env.State() == EnvironmentState::Tide;
    const bool tideEbbing = tideActive && env.Tide() == TideDirection::Ebbing;
    const bool storm = env.State() == EnvironmentState::OriginiumStorm;
    if (tideActive && !m_hasFluid && game.Level().defaultAtmosphere.tideLevel) {
        const float target = env.WaterHeight() * std::clamp(settings.visualHeightScale, 0.20F, 1.20F);
        std::vector<glm::vec4> initial;
        initial.reserve(m_terrainCpu.size());
        for (const auto& terrainSample : m_terrainCpu) {
            const float depth = terrainSample.g > 0.5F || terrainSample.b > 0.5F
                ? 0.0F : std::max(0.0F, target - terrainSample.r);
            initial.emplace_back(depth, 0.0F, 0.0F, 0.0F);
        }
        glTextureSubImage2D(m_state[m_curr]->Id(), 0, 0, 0, m_simWidth, m_simHeight,
                            GL_RGBA, GL_FLOAT, initial.data());
    }
    if (tideActive || settings.highGroundSpring) {
        m_hasFluid = true;
    }
    if (!m_hasFluid || delta <= 0.0F) {
        return;
    }

    // Collect interactive fluid impulses (wading enemies, falling pillars, projectiles).
    m_impulses.clear();
    for (const auto& enemy : game.Enemies()) {
        if (m_impulses.size() >= kMaxImpulses) break;
        const glm::vec3 pos = game.EnemyDisplayPosition(enemy);
        m_impulses.push_back({{pos.x, pos.z, 0.42F, 0.065F}, {0.35F, 0.65F, 0.0F, 0.0F}});
    }
    for (const auto& pillar : game.Pillars()) {
        if (m_impulses.size() >= kMaxImpulses) break;
        if (!pillar.collapsed && pillar.fallStep && pillar.fallElapsed >= Game::kPillarFallSeconds * 0.65F) {
            const glm::vec3 pc = game.Grid().CellCenter(pillar.cell);
            const glm::vec2 step{static_cast<float>(pillar.fallStep->x), static_cast<float>(pillar.fallStep->z)};
            m_impulses.push_back({{pc.x + step.x * 0.8F, pc.z + step.y * 0.8F, 0.95F, 0.28F},
                                  {step.x * 1.4F, 1.0F, step.y * 1.4F, 0.0F}});
        }
    }
    for (const auto& proj : game.Projectiles()) {
        if (m_impulses.size() >= kMaxImpulses) break;
        m_impulses.push_back({{proj.position.x, proj.position.z, 0.30F, 0.045F}, {0.0F, 0.35F, 0.0F, 0.0F}});
    }
    m_impulseBuffer.Upload(m_impulses.data(), m_impulses.size() * sizeof(FluidImpulse));
    m_impulseBuffer.Bind(kImpulseBinding);

    constexpr int kSubsteps = 6;
    const float subDt = delta / static_cast<float>(kSubsteps);
    const GLuint groupsX = static_cast<GLuint>((m_simWidth + 15) / 16);
    const GLuint groupsY = static_cast<GLuint>((m_simHeight + 15) / 16);

    for (int step = 0; step < kSubsteps; ++step) {
        const int next = 1 - m_curr;

        // Pass 1: Update virtual-pipe fluxes.
        glBindImageTexture(0, m_terrainHeight->Id(), 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32F);
        glBindImageTexture(1, m_state[m_curr]->Id(), 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32F);
        glBindImageTexture(2, m_flux[m_curr]->Id(), 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32F);
        glBindImageTexture(3, m_flux[next]->Id(), 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA32F);
        m_fluxShader.Use();
        glUniform2f(glGetUniformLocation(m_fluxShader.Id(), "uGridMin"), m_gridMin.x, m_gridMin.y);
        glUniform2f(glGetUniformLocation(m_fluxShader.Id(), "uGridSize"), m_gridSize.x, m_gridSize.y);
        m_fluxShader.SetFloat("uSubDt", subDt);
        m_fluxShader.SetFloat("uGravity", settings.gravity);
        m_fluxShader.SetFloat("uDamping", settings.damping);
        m_fluxShader.SetFloat("uWindForce", settings.windWaveForce);
        m_fluxShader.SetFloat("uTime", now);
        m_fluxShader.SetInt("uStorm", storm);
        glDispatchCompute(groupsX, groupsY, 1);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);

        // Pass 2: Integrate water height, velocity, spring/tide, pit drain, impulses, and foam.
        glBindImageTexture(0, m_terrainHeight->Id(), 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32F);
        glBindImageTexture(1, m_state[m_curr]->Id(), 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32F);
        glBindImageTexture(2, m_flux[next]->Id(), 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32F);
        glBindImageTexture(3, m_state[next]->Id(), 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA32F);
        m_integrateShader.Use();
        glUniform2f(glGetUniformLocation(m_integrateShader.Id(), "uGridMin"), m_gridMin.x, m_gridMin.y);
        glUniform2f(glGetUniformLocation(m_integrateShader.Id(), "uGridSize"), m_gridSize.x, m_gridSize.y);
        m_integrateShader.SetFloat("uSubDt", subDt);
        m_integrateShader.SetInt("uImpulseCount", step == 0 ? static_cast<int>(m_impulses.size()) : 0);
        m_integrateShader.SetFloat("uRippleStrength", settings.rippleStrength);
        m_integrateShader.SetInt("uSpringEnabled", settings.highGroundSpring);
        glUniform2f(glGetUniformLocation(m_integrateShader.Id(), "uSpringPosA"), m_springPosA.x, m_springPosA.y);
        glUniform2f(glGetUniformLocation(m_integrateShader.Id(), "uSpringPosB"), m_springPosB.x, m_springPosB.y);
        m_integrateShader.SetInt("uTideActive", tideActive);
        m_integrateShader.SetInt("uTideEbbing", tideEbbing);
        m_integrateShader.SetFloat("uTideTarget", env.WaterHeight() * std::clamp(settings.visualHeightScale, 0.20F, 1.20F));
        m_integrateShader.SetFloat("uPitDrainRate", 2.60F);
        glDispatchCompute(groupsX, groupsY, 1);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);

        m_curr = next;
    }
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kImpulseBinding, 0);

    // Update dynamic GL_R16F wetness map directly from SWE water depth (m_state[m_curr]).
    if (terrain.dynamicWetness || terrain.viewWetness) {
        const int wetNext = 1 - m_wetCurr;
        glBindImageTexture(0, m_state[m_curr]->Id(), 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32F);
        glBindImageTexture(1, m_wetness[m_wetCurr]->Id(), 0, GL_FALSE, 0, GL_READ_ONLY, GL_R16F);
        glBindImageTexture(2, m_wetness[wetNext]->Id(), 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_R16F);
        m_wetnessShader.Use();
        m_wetnessShader.SetFloat("uDt", delta);
        m_wetnessShader.SetFloat("uDryRate", std::max(terrain.dryRate, 0.005F));
        glDispatchCompute(groupsX, groupsY, 1);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
        m_wetCurr = wetNext;
    }
    glBindImageTextures(0, 4, nullptr);
    glUseProgram(0);
}

void WaterFluidSim::DrawPatches() const {
    glPatchParameteri(GL_PATCH_VERTICES, 4);
    glBindVertexArray(m_patchVao);
    glDrawElements(GL_PATCHES, m_patchIndexCount, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);
}
