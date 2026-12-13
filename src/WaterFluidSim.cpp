#include "WaterFluidSim.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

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
    // One outstanding report. Only inspect the coherent word after its fence signals.
    constexpr GLbitfield flags = GL_MAP_READ_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
    glCreateBuffers(1, &m_activityBuffer);
    glNamedBufferStorage(m_activityBuffer, sizeof(GLuint), nullptr, flags);
    m_activity = static_cast<const GLuint*>(glMapNamedBufferRange(m_activityBuffer, 0, sizeof(GLuint), flags));
    if (!m_activity) {
        glDeleteBuffers(1, &m_activityBuffer);
        throw std::runtime_error("Cannot map SWE activity buffer");
    }

    glCreateVertexArrays(1, &m_patchVao);
    glCreateBuffers(1, &m_patchVbo);
    glVertexArrayVertexBuffer(m_patchVao, 0, m_patchVbo, 0, sizeof(glm::vec3));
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
    // Four independent half-tile patches per bed. Even a 6x7 board has exact tile seams.
    std::vector<glm::vec3> vertices;
    vertices.reserve(static_cast<std::size_t>(grid.CellsX()) * grid.CellsZ() * 16);
    const float half = grid.TileSize() * 0.5F;
    const auto origin = grid.Min();
    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            const auto& tile = grid.At({x, z});
            if (tile.kind == TileKind::Void || tile.kind == TileKind::Pit) continue;
            for (int j = 0; j < 2; ++j) {
                for (int i = 0; i < 2; ++i) {
                    const float left = origin.x + (2 * x + i) * half;
                    const float top = origin.z + (2 * z + j) * half;
                    vertices.emplace_back(left, tile.height, top);
                    vertices.emplace_back(left + half, tile.height, top);
                    vertices.emplace_back(left + half, tile.height, top + half);
                    vertices.emplace_back(left, tile.height, top + half);
                }
            }
        }
    }
    m_patchVertexCount = static_cast<GLsizei>(vertices.size());
    glNamedBufferData(m_patchVbo, static_cast<GLsizeiptr>(vertices.size() * sizeof(glm::vec3)),
                      vertices.data(), GL_STATIC_DRAW);
}

WaterFluidSim::~WaterFluidSim() {
    if (m_activityFence) glDeleteSync(m_activityFence);
    glUnmapNamedBuffer(m_activityBuffer);
    glDeleteBuffers(1, &m_activityBuffer);
    glDeleteBuffers(1, &m_patchVbo);
    glDeleteVertexArrays(1, &m_patchVao);
}

void WaterFluidSim::ClearFlow() {
    glMemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT);
    constexpr float zero[4]{0.0F, 0.0F, 0.0F, 0.0F};
    for (int i = 0; i < 2; ++i) {
        glClearTexImage(m_state[i]->Id(), 0, GL_RGBA, GL_FLOAT, zero);
        glClearTexImage(m_flux[i]->Id(), 0, GL_RGBA, GL_FLOAT, zero);
    }
    m_curr = 0;
}

void WaterFluidSim::Reset() {
    if (!Ready()) return;
    ClearFlow();
    for (const auto& wet : m_wetness) glClearTexImage(wet->Id(), 0, GL_RED, GL_FLOAT, nullptr);
    m_wetCurr = 0;
    m_hasFluid = false;
    m_hasWetness = false;
    if (m_activityFence) glDeleteSync(m_activityFence);
    m_activityFence = nullptr;
}

void WaterFluidSim::OnResetHistory() {
    Reset();
    m_previousTime = -1.0F;
    m_obstacleHash.reset();
}

void WaterFluidSim::OnLevelRebuilt(const Game& game) {
    RebuildForLevel(game.Grid(), game.Level().springCells);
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
    m_hasSpring = grid.Contains(springCells[0]) || grid.Contains(springCells[1]);
    m_springPosA = position(springCells[0]);
    m_springPosB = position(springCells[1]);
    m_obstacleHash.reset();
}

void WaterFluidSim::RefreshTerrainIfNeeded(const Game& game) {
    const std::uint64_t hash = ComputeObstacleHash(game);
    if (hash == m_obstacleHash) {
        return;
    }
    const bool changed = m_obstacleHash.has_value();
    m_obstacleHash = hash;
    if (changed) glMemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT);
    const auto& grid = game.Grid();
    const auto& pillars = game.Level().pillarCells;
    m_lowestBed = std::numeric_limits<float>::max();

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
            // R = bed, G = dynamic solid, B = sink, A = domain (see water_domain.glsl).
            const bool drain = tile.kind == TileKind::Void || tile.kind == TileKind::Pit;
            const auto center = grid.CellCenter({cx, cz});
            const glm::vec2 pos{center.x, center.z};
            const bool spring = pos == m_springPosA || pos == m_springPosB;
            const bool wall = tile.kind == TileKind::Obstacle &&
                              std::find(pillars.begin(), pillars.end(), TileCoord{cx, cz}) == pillars.end();
            const float domain = drain ? 3.0F : spring ? 1.0F : wall ? 2.0F : 0.0F;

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
            auto& sample = m_terrainCpu[static_cast<std::size_t>(y) * m_simWidth + x];
            if (domain < 2.0F && obstacleMask == 0.0F) m_lowestBed = std::min(m_lowestBed, bedHeight);
            sample = {bedHeight, obstacleMask, drain ? 1.0F : 0.0F, domain};
        }
        // No simulation tick is guaranteed between a paused placement and removal.
        // Clear occupied runs in both buffers, leaving the rest of the pool intact.
        if (!changed) continue;
        for (int x = 0; x < m_simWidth;) {
            const int start = x;
            while (x < m_simWidth && m_terrainCpu[static_cast<std::size_t>(y) * m_simWidth + x].g > 0.5F) ++x;
            if (start == x) { ++x; continue; }
            for (int i = 0; i < 2; ++i) {
                for (GLuint id : {m_state[i]->Id(), m_flux[i]->Id(), m_wetness[i]->Id()}) {
                    glClearTexSubImage(id, 0, start, y, 0, x - start, 1, 1, GL_RED, GL_FLOAT, nullptr);
                }
            }
        }
    }
    glTextureSubImage2D(m_terrainHeight->Id(), 0, 0, 0, m_simWidth, m_simHeight,
                        GL_RGBA, GL_FLOAT, m_terrainCpu.data());
}

bool WaterFluidSim::Update(const Game& game, const WaterSettings& settings, const TerrainPbrSettings& terrain) {
    RefreshTerrainIfNeeded(game);

    const auto& env = game.GetEnvironment();
    const float now = env.AnimationTime();
    if (now < m_previousTime) {
        Reset();
    }
    const float delta = m_previousTime < 0.0F ? 0.0F : std::clamp(now - m_previousTime, 0.0F, 0.05F);
    m_previousTime = now;

    const bool springActive = settings.highGroundSpring && m_hasSpring;
    const bool tideActive = env.State() == EnvironmentState::Tide;
    const float target = env.WaterHeight() * std::clamp(settings.visualHeightScale, 0.20F, 1.20F);
    const bool supplied = springActive || (tideActive && target > m_lowestBed);
    bool textureWork = false;
    // A new source invalidates an older dry report. Never retire on a paused frame.
    if (m_activityFence && (supplied || delta > 0.0F)) {
        const GLenum status = supplied ? GL_ALREADY_SIGNALED : glClientWaitSync(m_activityFence, 0, 0);
        if (status != GL_TIMEOUT_EXPIRED) {
            if (!supplied && (status == GL_ALREADY_SIGNALED || status == GL_CONDITION_SATISFIED)) {
                // Even with zero depth the last step may retain foam and outgoing flux.
                if (m_hasFluid && (*m_activity & 1U) == 0) {
                    ClearFlow();
                    m_hasFluid = false;
                    textureWork = true;
                }
                m_hasWetness = (*m_activity & 2U) != 0;
            }
            glDeleteSync(m_activityFence);
            m_activityFence = nullptr;
        }
    }
    const bool tideEbbing = tideActive && env.Tide() == TideDirection::Ebbing;
    const bool storm = env.State() == EnvironmentState::OriginiumStorm;
    if (tideActive && target > m_lowestBed && !m_hasFluid && game.Level().defaultAtmosphere.tideLevel) {
        textureWork = true;
        std::vector<glm::vec4> initial;
        initial.reserve(m_terrainCpu.size());
        for (const auto& terrainSample : m_terrainCpu) {
            const float depth = terrainSample.g > 0.5F || terrainSample.a >= 2.0F
                ? 0.0F : std::max(0.0F, target - terrainSample.r);
            initial.emplace_back(depth, 0.0F, 0.0F, 0.0F);
        }
        glTextureSubImage2D(m_state[m_curr]->Id(), 0, 0, 0, m_simWidth, m_simHeight,
                            GL_RGBA, GL_FLOAT, initial.data());
    }
    m_hasFluid |= supplied;
    if ((!m_hasFluid && !m_hasWetness) || delta <= 0.0F) return textureWork;

    const GLuint groupsX = static_cast<GLuint>((m_simWidth + 15) / 16);
    const GLuint groupsY = static_cast<GLuint>((m_simHeight + 15) / 16);

    if (m_hasFluid) {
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
            m_fluxShader.SetFloat("uFloodLevel", tideActive ? target : 0.0F);
            m_fluxShader.SetInt("uSpringEnabled", springActive);
            m_fluxShader.SetFloat("uSubDt", subDt);
            m_fluxShader.SetFloat("uGravity", settings.gravity);
            m_fluxShader.SetFloat("uDamping", settings.damping);
            m_fluxShader.SetFloat("uWindForce", settings.windWaveForce);
            m_fluxShader.SetFloat("uTime", now);
            m_fluxShader.SetInt("uStorm", storm);
            glDispatchCompute(groupsX, groupsY, 1);
            glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);

            // Pass 2: Integrate water height, velocity, spring/tide, sinks, impulses, and foam.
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
            m_integrateShader.SetInt("uSpringEnabled", springActive);
            glUniform2f(glGetUniformLocation(m_integrateShader.Id(), "uSpringPosA"), m_springPosA.x, m_springPosA.y);
            glUniform2f(glGetUniformLocation(m_integrateShader.Id(), "uSpringPosB"), m_springPosB.x, m_springPosB.y);
            m_integrateShader.SetInt("uTideActive", tideActive);
            m_integrateShader.SetInt("uTideEbbing", tideEbbing);
            m_integrateShader.SetFloat("uTideTarget", target);
            glDispatchCompute(groupsX, groupsY, 1);
            glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);

            m_curr = next;
        }
    }
    // Reuse SSBO slot 3 after impulses. A wet-only tail never runs the six SWE substeps.
    const bool report = !supplied && !m_activityFence;
    if (report) {
        glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
        const GLuint zero = 0;
        glClearNamedBufferData(m_activityBuffer, GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, &zero);
    }
    // Update dynamic GL_R16F wetness map directly from SWE water depth (m_state[m_curr]).
    if (report || m_hasWetness || terrain.dynamicWetness || terrain.viewWetness) {
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kImpulseBinding, m_activityBuffer);
        const int wetNext = 1 - m_wetCurr;
        glBindImageTexture(0, m_state[m_curr]->Id(), 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32F);
        glBindImageTexture(1, m_wetness[m_wetCurr]->Id(), 0, GL_FALSE, 0, GL_READ_ONLY, GL_R16F);
        glBindImageTexture(2, m_wetness[wetNext]->Id(), 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_R16F);
        glBindImageTexture(3, m_terrainHeight->Id(), 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA32F);
        m_wetnessShader.Use();
        m_wetnessShader.SetInt("uReportActivity", report);
        m_wetnessShader.SetFloat("uDt", delta);
        m_wetnessShader.SetFloat("uDryRate", std::max(terrain.dryRate, 0.005F));
        glDispatchCompute(groupsX, groupsY, 1);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
        m_wetCurr = wetNext;
        m_hasWetness = true;
        if (report) {
            glMemoryBarrier(GL_CLIENT_MAPPED_BUFFER_BARRIER_BIT);
            m_activityFence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        }
    }
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kImpulseBinding, 0);
    glBindImageTextures(0, 4, nullptr);
    glUseProgram(0);
    return true;
}

void WaterFluidSim::DrawPatches() const {
    if (!m_patchVertexCount) return;
    GLint oldPatchSize = 0, oldVao = 0;
    glGetIntegerv(GL_PATCH_VERTICES, &oldPatchSize);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &oldVao);
    glPatchParameteri(GL_PATCH_VERTICES, 4);
    glBindVertexArray(m_patchVao);
    glDrawArrays(GL_PATCHES, 0, m_patchVertexCount);
    glBindVertexArray(static_cast<GLuint>(oldVao));
    glPatchParameteri(GL_PATCH_VERTICES, oldPatchSize);
}
