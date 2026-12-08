#include "VolumetricClouds.h"
#include "Game.h"
#include "GpuTimer.h"

#include <glm/gtc/matrix_inverse.hpp>

#include <algorithm>
#include <cmath>

namespace {
constexpr GLuint kShadowUnit = 16;
constexpr GLbitfield kImageBarrier = GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT;

glm::vec4 Profile(EnvironmentState state) {
    switch (state) {
        case EnvironmentState::Normal:          return {1.45F, 1.38F, 0.52F, 3.4F};
        case EnvironmentState::Tide:            return {0.76F, 1.25F, 0.82F, 4.1F};
        case EnvironmentState::Darkness:        return {1.65F, 0.85F, 0.58F, 2.4F};
        case EnvironmentState::Freeze:          return {3.40F, 0.50F, 0.66F, 2.6F};
        case EnvironmentState::OriginiumStorm:  return {0.61F, 1.65F, 0.91F, 4.7F};
    }
    return {1.45F, 1.10F, 0.52F, 3.0F};
}
}

VolumetricClouds::History::History(glm::ivec2 size)
    : color(size.x, size.y, GL_RGBA16F, GL_LINEAR), fbo(color) {}

VolumetricClouds::VolumetricClouds(const std::filesystem::path& shaders)
    : m_noiseShader(shaders / "cloud_noise.comp"),
      m_shadowShader(shaders / "cloud_shadow.comp"),
      m_traceShader(shaders / "fullscreen.vert", shaders / "cloud_trace.frag"),
      m_compositeShader(shaders / "fullscreen.vert", shaders / "cloud_composite.frag") {
    glCreateTextures(GL_TEXTURE_3D, 2, m_noise.data());
    for (std::size_t i = 0; i < m_noise.size(); ++i) {
        const int size = i == 0 ? 128 : 32;
        glTextureStorage3D(m_noise[i], 1, GL_RGBA8, size, size, size);
        glTextureParameteri(m_noise[i], GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTextureParameteri(m_noise[i], GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTextureParameteri(m_noise[i], GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTextureParameteri(m_noise[i], GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTextureParameteri(m_noise[i], GL_TEXTURE_WRAP_R, GL_REPEAT);
    }
    RebuildNoise();
    constexpr float white = 1.0F;
    glClearTexImage(m_white.Id(), 0, GL_RED, GL_FLOAT, &white);
    constexpr GLint gray[] = {GL_RED, GL_RED, GL_RED, GL_ONE};
    glTextureParameteriv(m_shadow.Id(), GL_TEXTURE_SWIZZLE_RGBA, gray);
    glCreateBuffers(1, &m_boundsUbo);
    const glm::vec4 initialBounds{m_shadowMin, m_shadowSize};
    glNamedBufferStorage(m_boundsUbo, sizeof(glm::vec4), &initialBounds, GL_DYNAMIC_STORAGE_BIT);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, m_boundsUbo);
}

void VolumetricClouds::UploadShadowBounds() const {
    const glm::vec4 bounds{m_shadowMin, m_shadowSize};
    glNamedBufferSubData(m_boundsUbo, 0, sizeof(glm::vec4), &bounds);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, m_boundsUbo);
}

void VolumetricClouds::OnLevelRebuilt(const Game& game) {
    const MapGrid& grid = game.Grid();
    m_shadowMin = {grid.Min().x - 2.0F, grid.Min().z - 2.0F};
    m_shadowSize = {(grid.Max().x - grid.Min().x) + 4.0F, (grid.Max().z - grid.Min().z) + 4.0F};
    m_boundsDirty = true;
    UploadShadowBounds();
    Invalidate();
}

void VolumetricClouds::RebuildNoise() {
    m_noiseShader.Use();
    for (std::size_t i = 0; i < m_noise.size(); ++i) {
        const int size = i == 0 ? 128 : 32;
        m_noiseShader.SetInt("uDetail", i != 0);
        glBindImageTexture(0, m_noise[i], 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA8);
        glDispatchCompute(size / 4, size / 4, size / 4);
    }
    glMemoryBarrier(kImageBarrier);
    glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);
    glUseProgram(0);
}

VolumetricClouds::~VolumetricClouds() {
    glDeleteBuffers(1, &m_boundsUbo);
    glDeleteTextures(static_cast<GLsizei>(m_noise.size()), m_noise.data());
}

void VolumetricClouds::Reset() {
    Invalidate();
    m_time = -1.0F;
    m_shadowActive = false;
    m_drift = glm::vec2(0);
    m_phase = 0;
}

void VolumetricClouds::SetDensity(const Shader& shader) const {
    shader.SetVec4("uCloudLayer", m_layer);
    shader.SetVec3("uCloudDrift", {m_drift, 0});
    shader.SetVec3("uCloudSunDirection", m_sun);
    glBindTextureUnit(0, m_noise[0]);
    glBindTextureUnit(1, m_noise[1]);
}

void VolumetricClouds::Prepare(const CloudSettings& settings, const Environment& env, glm::vec3 sun, bool paused,
                               GpuTimer& timer) {
    const float now = env.AnimationTime();
    if (now < m_time) Reset();
    const auto target = Profile(env.State());
    const float dt = m_time < 0.0F || paused ? 0.0F : now - m_time;
    const auto previousDrift = m_drift;
    if (m_time < 0.0F) {
        m_profile = target;
    } else if (paused && now == m_time) {
        // An environment override while paused takes effect without advancing the wind clock.
        if (env.State() != m_lastEnvironment) m_profile = target;
    } else {
        m_profile = glm::mix(m_profile, target, 1.0F - std::exp(-2.8F * dt));
    }
    m_lastEnvironment = env.State();
    m_drift += env.WindAt({0.0F, 0.0F}) * (0.018F * settings.wind * dt);
    const glm::vec4 layer{m_profile.x, m_profile.y,
                          std::clamp(m_profile.z + settings.coverage - 0.52F, 0.0F, 1.0F),
                          m_profile.w * settings.density};
    const bool modelChanged = m_time < 0.0F || layer != m_layer || sun != m_sun;
    if ((paused && modelChanged) || settings.coverage != m_coverage || settings.density != m_density) {
        Invalidate();
    }
    m_coverage = settings.coverage;
    m_density = settings.density;
    m_time = now;
    m_layer = layer;
    m_sun = sun;
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, m_boundsUbo);
    const bool project = settings.shadows && (!m_shadowActive || m_boundsDirty || modelChanged || m_drift != previousDrift ||
                                               settings.darken != m_darken);
    if (project) {
        m_shadowShader.Use();
        SetDensity(m_shadowShader);
        m_shadowShader.SetFloat("uMinimumTransmittance", 1.0F - settings.darken);
        glBindImageTexture(0, m_shadow.Id(), 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_R16F);
    }
    timer.Mark(GpuTimer::CloudShadowStart);
    if (project) {
        glDispatchCompute(16, 16, 1);
        glMemoryBarrier(kImageBarrier);
        m_boundsDirty = false;
    }
    timer.Mark(GpuTimer::CloudShadowEnd);
    if (project) {
        glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_R16F);
        glBindTextures(0, 2, nullptr);
    }
    m_darken = settings.darken;
    m_shadowActive = settings.shadows;
    glBindTextureUnit(kShadowUnit, ShadowPreview());
}

void VolumetricClouds::Draw(GLuint vao, GLuint scene, glm::ivec2 size, const glm::mat4& viewProjection,
                            const glm::mat4& prevViewProjection, GLuint transmittance, GLuint skyView,
                            glm::vec3 sunRadiance, bool moved, bool paused, const CloudSettings& settings) {
    if (size.x <= 0 || size.y <= 0) return;
    if (m_size != size) {
        m_size = size;
        const auto half = (size + 1) / 2;
        for (auto& target : m_history) target = std::make_unique<History>(half);
        Invalidate();
    }
    if (skyView != m_skyView || m_silver != settings.silver || m_steps != settings.steps ||
        (paused && (!m_wasPaused || sunRadiance != m_lastRadiance))) {
        Invalidate();
    }
    m_skyView = skyView;
    m_lastRadiance = sunRadiance;
    m_silver = settings.silver;
    m_steps = settings.steps;
    m_wasPaused = paused;
    if (!m_valid || !paused || moved) {
        const int next = 1 - m_current;
        const auto half = (size + 1) / 2;
        glBindFramebuffer(GL_FRAMEBUFFER, m_history[next]->fbo.Id());
        glViewport(0, 0, half.x, half.y);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_BLEND);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        glBindVertexArray(vao);
        m_traceShader.Use();
        SetDensity(m_traceShader);
        m_traceShader.SetMat4("uInvViewProj", glm::inverse(viewProjection));
        m_traceShader.SetMat4("uPrevViewProj", prevViewProjection);
        m_traceShader.SetVec3("uCloudSunRadiance", sunRadiance);
        m_traceShader.SetVec3("uCloudAmbient", {0.40F, 0.47F, 0.57F});
        m_traceShader.SetFloat("uSilver", settings.silver);
        m_traceShader.SetInt("uStepCount", settings.steps);
        m_traceShader.SetInt("uBayerFrame", m_phase);
        m_traceShader.SetInt("uHistoryValid", m_valid && !paused);
        m_traceShader.SetInt("uPhysicalSky", skyView != 0);
        glBindTextureUnit(2, m_history[m_current]->color.Id());
        glBindTextureUnit(3, transmittance);
        glBindTextureUnit(4, skyView);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindTextures(0, 5, nullptr);
        m_current = next;
        m_valid = true;
        if (!paused) m_phase = (m_phase + 1) % 16;
    }
    Composite(vao, scene, size, m_history[m_current]->color.Id(), false);
}

void VolumetricClouds::ShowShadow(GLuint vao, GLuint scene, glm::ivec2 size) const {
    Composite(vao, scene, size, ShadowPreview(), true);
}

void VolumetricClouds::Composite(GLuint vao, GLuint scene, glm::ivec2 size, GLuint texture, bool preview) const {
    glBindFramebuffer(GL_FRAMEBUFFER, scene);
    glViewport(0, 0, size.x, size.y);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glDepthMask(GL_FALSE);
    if (preview) {
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_BLEND);
    } else {
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glDepthRange(0.99999, 0.99999);
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    }
    glBindVertexArray(vao);
    m_compositeShader.Use();
    m_compositeShader.SetInt("uPreview", preview);
    glBindTextureUnit(0, texture);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindTextureUnit(0, 0);
    glBindVertexArray(0);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glDepthRange(0.0, 1.0);
}
