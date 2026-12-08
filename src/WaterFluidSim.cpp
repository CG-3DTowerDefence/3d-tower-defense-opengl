#include "WaterFluidSim.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr GLuint kImpulseBinding = 3;
constexpr std::size_t kMaxImpulses = 64;
constexpr int kPatchCols = 32;
constexpr int kPatchRows = 16;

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
    for (const auto& pillar : game.Pillars()) {
        mix(static_cast<std::uint64_t>(pillar.collapsed ? 1 : 2));
    }
    return hash;
}

} // namespace

WaterFluidSim::WaterFluidSim(const std::filesystem::path& shaderDir, const MapGrid& grid)
    : m_fluxShader(shaderDir / "swe_flux.comp"),
      m_integrateShader(shaderDir / "swe_integrate.comp"),
      m_wetnessShader(shaderDir / "swe_wetness.comp"),
      m_terrainHeight(kSimWidth, kSimHeight, GL_RGBA32F, GL_LINEAR),
      m_state{Texture2D(kSimWidth, kSimHeight, GL_RGBA32F, GL_LINEAR),
              Texture2D(kSimWidth, kSimHeight, GL_RGBA32F, GL_LINEAR)},
      m_flux{Texture2D(kSimWidth, kSimHeight, GL_RGBA32F, GL_NEAREST),
             Texture2D(kSimWidth, kSimHeight, GL_RGBA32F, GL_NEAREST)},
      m_wetness{Texture2D(kSimWidth, kSimHeight, GL_R16F, GL_LINEAR),
                Texture2D(kSimWidth, kSimHeight, GL_R16F, GL_LINEAR)},
      m_gridMin(grid.Min().x, grid.Min().z),
      m_gridSize(grid.Max().x - grid.Min().x, grid.Max().z - grid.Min().z),
      m_terrainCpu(static_cast<std::size_t>(kSimWidth) * kSimHeight, glm::vec4{0.0F}) {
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

    glCreateBuffers(1, &m_impulseBuffer);
    glNamedBufferStorage(m_impulseBuffer,
                         static_cast<GLsizeiptr>(kMaxImpulses * sizeof(FluidImpulse)),
                         nullptr, GL_DYNAMIC_STORAGE_BIT);

    // Build coarse quad patch mesh (32x16 quads = 512 patches) for hardware tessellation.
    std::vector<glm::vec3> vertices;
    vertices.reserve(static_cast<std::size_t>(kPatchCols + 1) * (kPatchRows + 1));
    for (int r = 0; r <= kPatchRows; ++r) {
        const float tz = static_cast<float>(r) / static_cast<float>(kPatchRows);
        const float z = m_gridMin.y + tz * m_gridSize.y;
        for (int c = 0; c <= kPatchCols; ++c) {
            const float tx = static_cast<float>(c) / static_cast<float>(kPatchCols);
            const float x = m_gridMin.x + tx * m_gridSize.x;
            vertices.emplace_back(x, 0.0F, z);
        }
    }
    std::vector<std::uint32_t> indices;
    indices.reserve(static_cast<std::size_t>(kPatchCols) * kPatchRows * 4);
    const std::uint32_t stride = static_cast<std::uint32_t>(kPatchCols + 1);
    for (int r = 0; r < kPatchRows; ++r) {
        for (int c = 0; c < kPatchCols; ++c) {
            const std::uint32_t i0 = static_cast<std::uint32_t>(r) * stride + static_cast<std::uint32_t>(c);
            const std::uint32_t i1 = i0 + 1;
            const std::uint32_t i2 = i0 + stride + 1;
            const std::uint32_t i3 = i0 + stride;
            indices.insert(indices.end(), {i0, i1, i2, i3});
        }
    }
    m_patchIndexCount = static_cast<GLsizei>(indices.size());

    glCreateVertexArrays(1, &m_patchVao);
    glCreateBuffers(1, &m_patchVbo);
    glCreateBuffers(1, &m_patchEbo);
    glNamedBufferData(m_patchVbo, static_cast<GLsizeiptr>(vertices.size() * sizeof(glm::vec3)),
                      vertices.data(), GL_STATIC_DRAW);
    glNamedBufferData(m_patchEbo, static_cast<GLsizeiptr>(indices.size() * sizeof(std::uint32_t)),
                      indices.data(), GL_STATIC_DRAW);
    glVertexArrayVertexBuffer(m_patchVao, 0, m_patchVbo, 0, sizeof(glm::vec3));
    glVertexArrayElementBuffer(m_patchVao, m_patchEbo);
    glVertexArrayAttribFormat(m_patchVao, 0, 3, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribBinding(m_patchVao, 0, 0);
    glEnableVertexArrayAttrib(m_patchVao, 0);

    Reset();
}

WaterFluidSim::~WaterFluidSim() {
    glDeleteBuffers(1, &m_impulseBuffer);
    glDeleteBuffers(1, &m_patchEbo);
    glDeleteBuffers(1, &m_patchVbo);
    glDeleteVertexArrays(1, &m_patchVao);
}

void WaterFluidSim::Reset() {
    constexpr float zero[4]{0.0F, 0.0F, 0.0F, 0.0F};
    for (int i = 0; i < 2; ++i) {
        glClearTexImage(m_state[i].Id(), 0, GL_RGBA, GL_FLOAT, zero);
        glClearTexImage(m_flux[i].Id(), 0, GL_RGBA, GL_FLOAT, zero);
        glClearTexImage(m_wetness[i].Id(), 0, GL_RED, GL_FLOAT, zero);
    }
    m_curr = 0;
    m_wetCurr = 0;
    m_hasFluid = false;
}

void WaterFluidSim::RebuildForLevel(const MapGrid& grid, const std::array<TileCoord, 2>& springCells) {
    m_gridMin = {grid.Min().x, grid.Min().z};
    m_gridSize = {grid.Max().x - grid.Min().x, grid.Max().z - grid.Min().z};
    const glm::vec3 cA = grid.CellCenter(springCells[0]);
    const glm::vec3 cB = grid.CellCenter(springCells[1]);
    m_springPosA = {cA.x, cA.z};
    m_springPosB = {cB.x, cB.z};
    m_obstacleHash = 0;
    m_previousTime = 0.0F;
    Reset();
}

void WaterFluidSim::RefreshTerrainIfNeeded(const Game& game) {
    const std::uint64_t hash = ComputeObstacleHash(game);
    if (hash == m_obstacleHash) {
        return;
    }
    m_obstacleHash = hash;
    const auto& grid = game.Grid();

    for (int y = 0; y < kSimHeight; ++y) {
        const float wz = m_gridMin.y + (static_cast<float>(y) + 0.5F) / static_cast<float>(kSimHeight) * m_gridSize.y;
        const int cz = std::clamp(static_cast<int>(std::floor((wz - m_gridMin.y) / grid.TileSize())),
                                  0, grid.CellsZ() - 1);
        for (int x = 0; x < kSimWidth; ++x) {
            const float wx = m_gridMin.x + (static_cast<float>(x) + 0.5F) / static_cast<float>(kSimWidth) * m_gridSize.x;
            const int cx = std::clamp(static_cast<int>(std::floor((wx - m_gridMin.x) / grid.TileSize())),
                                      0, grid.CellsX() - 1);
            const Tile& tile = grid.At({cx, cz});
            // R = pure ground bed height (never polluted by pillars/boxes/towers)
            // G = solid obstacle mask (route boxes & standing pillars)
            // B = deep pit INTERIOR mask (inset by 2 fluid texels from pit rim so rim stays wet & jitter-free)
            const float bedHeight = tile.height;
            float obstacleMask = 0.0F;
            float pitMask = 0.0F;
            if (tile.kind == TileKind::Pit) {
                const float insetX = 2.0F * (m_gridSize.x / static_cast<float>(kSimWidth));
                const float insetZ = 2.0F * (m_gridSize.y / static_cast<float>(kSimHeight));
                auto isPitAt = [&](float px, float pz) {
                    const int tx = std::clamp(static_cast<int>(std::floor((px - m_gridMin.x) / grid.TileSize())),
                                              0, grid.CellsX() - 1);
                    const int tz = std::clamp(static_cast<int>(std::floor((pz - m_gridMin.y) / grid.TileSize())),
                                              0, grid.CellsZ() - 1);
                    return grid.At({tx, tz}).kind == TileKind::Pit;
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
                    // Tight inner radius (0.25) inside the octagonal pillar so water hugs the stone walls cleanly.
                    constexpr float r = 0.25F;
                    if (dx * dx + dz * dz <= r * r) {
                        obstacleMask = 1.0F;
                        break;
                    }
                }
            }
            m_terrainCpu[static_cast<std::size_t>(y) * kSimWidth + x] =
                glm::vec4{bedHeight, obstacleMask, pitMask, 0.0F};
        }
    }
    glTextureSubImage2D(m_terrainHeight.Id(), 0, 0, 0, kSimWidth, kSimHeight,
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
    const float delta = std::clamp(now - m_previousTime, 0.0F, 0.05F);
    m_previousTime = now;

    const bool tideActive = env.State() == EnvironmentState::Tide;
    const bool tideEbbing = tideActive && env.Tide() == TideDirection::Ebbing;
    const bool storm = env.State() == EnvironmentState::OriginiumStorm;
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
    if (!m_impulses.empty()) {
        glNamedBufferSubData(m_impulseBuffer, 0,
                             static_cast<GLsizeiptr>(m_impulses.size() * sizeof(FluidImpulse)),
                             m_impulses.data());
    }
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kImpulseBinding, m_impulseBuffer);

    constexpr int kSubsteps = 6;
    const float subDt = delta / static_cast<float>(kSubsteps);
    const GLuint groupsX = (kSimWidth + 15) / 16;
    const GLuint groupsY = (kSimHeight + 15) / 16;

    for (int step = 0; step < kSubsteps; ++step) {
        const int next = 1 - m_curr;

        // Pass 1: Update virtual-pipe fluxes.
        glBindImageTexture(0, m_terrainHeight.Id(), 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32F);
        glBindImageTexture(1, m_state[m_curr].Id(), 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32F);
        glBindImageTexture(2, m_flux[m_curr].Id(), 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32F);
        glBindImageTexture(3, m_flux[next].Id(), 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA32F);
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
        glBindImageTexture(0, m_terrainHeight.Id(), 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32F);
        glBindImageTexture(1, m_state[m_curr].Id(), 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32F);
        glBindImageTexture(2, m_flux[next].Id(), 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32F);
        glBindImageTexture(3, m_state[next].Id(), 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA32F);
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

    // Step 13A: Update 256x128 GL_R16F dynamic wetness map directly from SWE water depth (m_state[m_curr]).
    if (terrain.dynamicWetness || terrain.viewWetness) {
        const int wetNext = 1 - m_wetCurr;
        glBindImageTexture(0, m_state[m_curr].Id(), 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32F);
        glBindImageTexture(1, m_wetness[m_wetCurr].Id(), 0, GL_FALSE, 0, GL_READ_ONLY, GL_R16F);
        glBindImageTexture(2, m_wetness[wetNext].Id(), 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_R16F);
        m_wetnessShader.Use();
        m_wetnessShader.SetFloat("uDt", delta);
        m_wetnessShader.SetFloat("uDryRate", std::max(terrain.dryRate, 0.005F));
        glDispatchCompute(groupsX, groupsY, 1);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
        m_wetCurr = wetNext;
    }
}

void WaterFluidSim::DrawPatches() const {
    glPatchParameteri(GL_PATCH_VERTICES, 4);
    glBindVertexArray(m_patchVao);
    glDrawElements(GL_PATCHES, m_patchIndexCount, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);
}
