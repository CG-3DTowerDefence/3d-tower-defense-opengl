#include "ScreenEffects.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

namespace {

constexpr int kMotionBlurTileSize = 16;
constexpr int kLutSize = 32;
constexpr int kFroxelW = 160;
constexpr int kFroxelH = 90;
constexpr int kFroxelD = 64;

GLuint CreateFroxelTexture3D() {
    GLuint tex = 0;
    glCreateTextures(GL_TEXTURE_3D, 1, &tex);
    glTextureStorage3D(tex, 1, GL_RGBA16F, kFroxelW, kFroxelH, kFroxelD);
    glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    return tex;
}

glm::vec3 ApplySCurve(glm::vec3 c, float contrast) {
    // Smooth filmic S-curve around 0.5 in sRGB space.
    const glm::vec3 s = c * c * (glm::vec3{3.0F} - 2.0F * c);
    return glm::clamp(glm::mix(c, s, contrast), glm::vec3{0.0F}, glm::vec3{1.0F});
}

glm::vec3 AdjustSaturation(glm::vec3 c, float sat) {
    const float luma = glm::dot(c, glm::vec3{0.2126F, 0.7152F, 0.0722F});
    return glm::clamp(glm::mix(glm::vec3{luma}, c, sat), glm::vec3{0.0F}, glm::vec3{1.0F});
}

glm::vec3 GradeLutColor(glm::vec3 c, int envIndex) {
    // EnvironmentState order: 0 Normal, 1 Tide, 2 Darkness, 3 Freeze, 4 OriginiumStorm
    const float luma = glm::dot(c, glm::vec3{0.2126F, 0.7152F, 0.0722F});
    const float shadowW = 1.0F - glm::smoothstep(0.0F, 0.55F, luma);
    const float highW = glm::smoothstep(0.45F, 1.0F, luma);
    switch (envIndex) {
        case 0: { // Normal: crisp cinematic contrast, subtle cool shadows / warm highlights
            glm::vec3 out = ApplySCurve(c, 0.22F);
            out += shadowW * glm::vec3{-0.012F, 0.002F, 0.018F};
            out += highW * glm::vec3{0.016F, 0.008F, -0.008F};
            return AdjustSaturation(out, 1.06F);
        }
        case 1: { // Tide: deep ocean teal/cyan midtones & crisp highlights
            glm::vec3 out = ApplySCurve(c, 0.26F);
            out *= glm::vec3{0.91F, 1.02F, 1.08F};
            out += shadowW * glm::vec3{-0.025F, 0.016F, 0.036F};
            out += highW * glm::vec3{0.006F, 0.018F, 0.022F};
            return AdjustSaturation(out, 1.08F);
        }
        case 2: { // Darkness: high-contrast cool dark shadows, warm amber spotlight preservation
            glm::vec3 out = ApplySCurve(c, 0.36F);
            out += shadowW * glm::vec3{-0.028F, -0.014F, 0.024F};
            out += highW * glm::vec3{0.042F, 0.020F, -0.018F};
            return AdjustSaturation(out, 1.12F);
        }
        case 3: { // Freeze: transparent icy cool blue tint with clean bright snow highlights
            glm::vec3 out = ApplySCurve(c, 0.18F);
            out *= glm::vec3{0.90F, 0.99F, 1.10F};
            out += shadowW * glm::vec3{-0.018F, 0.014F, 0.044F};
            out += highW * glm::vec3{0.012F, 0.022F, 0.032F};
            return AdjustSaturation(out, 0.96F);
        }
        case 4: { // OriginiumStorm: amber-orange disaster highlights + dark violet shadow pressure
            glm::vec3 out = ApplySCurve(c, 0.32F);
            out *= glm::vec3{1.06F, 0.95F, 0.96F};
            out += shadowW * glm::vec3{0.024F, -0.016F, 0.038F};
            out += highW * glm::vec3{0.052F, 0.018F, -0.032F};
            return AdjustSaturation(out, 1.14F);
        }
        default:
            return c;
    }
}

GLuint CreateProceduralLut3D(int envIndex) {
    std::vector<std::uint8_t> data(static_cast<std::size_t>(kLutSize) * kLutSize * kLutSize * 4U);
    std::size_t offset = 0;
    for (int b = 0; b < kLutSize; ++b) {
        const float bf = static_cast<float>(b) / static_cast<float>(kLutSize - 1);
        for (int g = 0; g < kLutSize; ++g) {
            const float gf = static_cast<float>(g) / static_cast<float>(kLutSize - 1);
            for (int r = 0; r < kLutSize; ++r) {
                const float rf = static_cast<float>(r) / static_cast<float>(kLutSize - 1);
                const glm::vec3 graded = glm::clamp(GradeLutColor({rf, gf, bf}, envIndex),
                                                    glm::vec3{0.0F}, glm::vec3{1.0F});
                data[offset++] = static_cast<std::uint8_t>(std::lround(graded.r * 255.0F));
                data[offset++] = static_cast<std::uint8_t>(std::lround(graded.g * 255.0F));
                data[offset++] = static_cast<std::uint8_t>(std::lround(graded.b * 255.0F));
                data[offset++] = 255U;
            }
        }
    }
    GLuint tex = 0;
    glCreateTextures(GL_TEXTURE_3D, 1, &tex);
    glTextureStorage3D(tex, 1, GL_RGBA8, kLutSize, kLutSize, kLutSize);
    glTextureSubImage3D(tex, 0, 0, 0, 0, kLutSize, kLutSize, kLutSize, GL_RGBA, GL_UNSIGNED_BYTE, data.data());
    glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    return tex;
}

glm::ivec2 HalfSize(glm::ivec2 size) {
    return glm::max(size / 2, glm::ivec2{1});
}

void BeginFullscreen(GLuint vao) {
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glBindVertexArray(vao);
}

} // namespace

ScreenEffects::Target::Target(glm::ivec2 extent, GLenum format, GLint filter)
    : size(extent), color(size.x, size.y, format, filter), framebuffer(color) {}

void ScreenEffects::Target::Bind() const {
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer.Id());
    glViewport(0, 0, size.x, size.y);
}

ScreenEffects::SsaoTargets::SsaoTargets(glm::ivec2 extent)
    : raw(extent, GL_R16F, GL_NEAREST),
      horizontal(extent, GL_R16F, GL_NEAREST),
      filtered(extent, GL_R16F, GL_LINEAR) {
    constexpr GLint grayscale[]{GL_RED, GL_RED, GL_RED, GL_ONE};
    glTextureParameteriv(raw.color.Id(), GL_TEXTURE_SWIZZLE_RGBA, grayscale);
    glTextureParameteriv(filtered.color.Id(), GL_TEXTURE_SWIZZLE_RGBA, grayscale);
}

ScreenEffects::HdrFilterTargets::HdrFilterTargets(glm::ivec2 extent)
    : raw(extent, GL_RGBA16F, GL_LINEAR),
      horizontal(extent, GL_RGBA16F, GL_LINEAR),
      filtered(extent, GL_RGBA16F, GL_LINEAR) {}

ScreenEffects::ScreenEffects(const std::filesystem::path& shaderDir)
    : m_downsample(shaderDir / "fullscreen.vert", shaderDir / "bloom_downsample.frag"),
      m_upsample(shaderDir / "fullscreen.vert", shaderDir / "bloom_upsample.frag"),
      m_ssao(shaderDir / "fullscreen.vert", shaderDir / "ssao.frag"),
      m_bilateral(shaderDir / "fullscreen.vert", shaderDir / "ssao_bilateral.frag"),
      m_ssgi(shaderDir / "fullscreen.vert", shaderDir / "ssgi.frag"),
      m_ssgiBilateral(shaderDir / "fullscreen.vert", shaderDir / "ssgi_filter.frag"),
      m_ssgiComposite(shaderDir / "fullscreen.vert", shaderDir / "ssgi_filter.frag", "#define TD_SSGI_COMPOSITE\n"),
      m_volumetric(shaderDir / "fullscreen.vert", shaderDir / "volumetric_lights.frag"),
      m_volumetricBilateral(shaderDir / "fullscreen.vert", shaderDir / "volumetric_bilateral.frag"),
      m_volumetricComposite(shaderDir / "fullscreen.vert", shaderDir / "volumetric_composite.frag"),
      m_froxelInjectShader(shaderDir / "froxel_inject.comp"),
      m_froxelIntegrateShader(shaderDir / "froxel_integrate.comp"),
      m_froxelApplyShader(shaderDir / "fullscreen.vert", shaderDir / "froxel_apply.frag"),
      m_dof(shaderDir / "fullscreen.vert", shaderDir / "dof_bokeh.frag"),
      m_taa(shaderDir / "fullscreen.vert", shaderDir / "taa.frag"),
      m_mbTileMax(shaderDir / "fullscreen.vert", shaderDir / "motion_blur_tilemax.frag"),
      m_mbNeighborMax(shaderDir / "fullscreen.vert", shaderDir / "motion_blur_neighbormax.frag"),
      m_mbReconstruct(shaderDir / "fullscreen.vert", shaderDir / "motion_blur.frag"),
      m_lumHistogram(shaderDir / "luminance_histogram.comp"),
      m_lumAdapt(shaderDir / "luminance_adapt.comp"),
      m_noise(4, 4, GL_RG16F, GL_NEAREST) {
    std::mt19937 random{5401};
    std::uniform_real_distribution<float> unit{0.0F, 1.0F};
    constexpr float tau = 6.28318530718F;
    std::array<glm::vec4, 24> kernel;
    for (std::size_t i = 0; i < kernel.size(); ++i) {
        const float z = unit(random);
        const float phi = unit(random) * tau;
        const float xy = std::sqrt(1.0F - z * z);
        const float t = static_cast<float>(i) / static_cast<float>(kernel.size() - 1);
        const float length = glm::mix(0.10F, 1.0F, t * t) * glm::mix(0.65F, 1.0F, unit(random));
        kernel[i] = glm::vec4{glm::vec3{std::cos(phi) * xy, std::sin(phi) * xy, z} * length, 0.0F};
    }
    std::array<glm::vec2, 16> rotations;
    for (auto& pair : rotations) {
        const float angle = unit(random) * tau;
        pair = {std::cos(angle), std::sin(angle)};
    }
    glTextureParameteri(m_noise.Id(), GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTextureParameteri(m_noise.Id(), GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTextureSubImage2D(m_noise.Id(), 0, 0, 0, 4, 4, GL_RG, GL_FLOAT, rotations.data());
    m_ssao.Use();
    m_ssao.SetVec4Array("uKernel", kernel.data(), static_cast<int>(kernel.size()));
    glUseProgram(0);

    glCreateBuffers(1, &m_histBuffer);
    glNamedBufferStorage(m_histBuffer, static_cast<GLsizeiptr>(256U * sizeof(std::uint32_t)), nullptr, 0);

    const std::array<float, 4> initExposure{0.18F, 1.0F, 1.0F, 0.0F};
    glCreateBuffers(1, &m_exposureBuffer);
    glNamedBufferStorage(m_exposureBuffer, static_cast<GLsizeiptr>(initExposure.size() * sizeof(float)),
                         initExposure.data(), GL_DYNAMIC_STORAGE_BIT);

    for (int i = 0; i < static_cast<int>(m_luts.size()); ++i) {
        m_luts[static_cast<std::size_t>(i)] = CreateProceduralLut3D(i);
    }
}

ScreenEffects::~ScreenEffects() {
    if (m_histBuffer != 0) {
        glDeleteBuffers(1, &m_histBuffer);
    }
    if (m_exposureBuffer != 0) {
        glDeleteBuffers(1, &m_exposureBuffer);
    }
    for (GLuint tex : m_luts) {
        if (tex != 0) {
            glDeleteTextures(1, &tex);
        }
    }
    for (GLuint tex : m_froxelInject) {
        if (tex != 0) {
            glDeleteTextures(1, &tex);
        }
    }
    if (m_froxelIntegrated != 0) {
        glDeleteTextures(1, &m_froxelIntegrated);
    }
}

void ScreenEffects::Resize(glm::ivec2 extent) {
    if (extent.x <= 0 || extent.y <= 0 || extent == m_extent) {
        return;
    }
    for (auto& mip : m_bloom) {
        mip.reset();
    }
    m_ao.reset();
    m_gi.reset();
    m_vol.reset();
    m_taaHistory[0].reset();
    m_taaHistory[1].reset();
    m_taaDebug.reset();
    m_taaHistoryValid = false;
    m_mbTileTarget.reset();
    m_mbNeighborTarget.reset();
    m_froxelHistoryValid = false;
    m_extent = extent;
}

void ScreenEffects::DrawBloom(GLuint fullscreenVao, GLuint hdrColor, const BloomSettings& settings) {
    if (m_extent.x <= 0 || m_extent.y <= 0) {
        return;
    }
    if (!m_bloom.front()) {
        auto size = m_extent;
        for (auto& mip : m_bloom) {
            size = HalfSize(size);
            mip = std::make_unique<Target>(size, GL_R11F_G11F_B10F, GL_LINEAR);
        }
    }

    BeginFullscreen(fullscreenVao);
    m_downsample.Use();
    m_downsample.SetFloat("uThreshold", settings.threshold);
    m_downsample.SetFloat("uKnee", settings.knee);
    GLuint source = hdrColor;
    for (const auto& mip : m_bloom) {
        mip->Bind();
        glBindTextureUnit(0, source);
        m_downsample.SetInt("uFirst", source == hdrColor);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        source = mip->color.Id();
    }

    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE);
    m_upsample.Use();
    m_upsample.SetFloat("uRadius", settings.radius);
    for (std::size_t i = m_bloom.size() - 1; i > 0; --i) {
        m_bloom[i - 1]->Bind();
        glBindTextureUnit(0, m_bloom[i]->color.Id());
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    glDisable(GL_BLEND);
    glBindTextureUnit(0, 0);
    glBindVertexArray(0);
}

void ScreenEffects::DrawSsao(GLuint fullscreenVao, const GBuffer& geometry, const glm::mat4& view,
                             const glm::mat4& projection, const SsaoSettings& settings) {
    if (m_extent.x <= 0 || m_extent.y <= 0) {
        return;
    }
    if (!m_ao) {
        m_ao = std::make_unique<SsaoTargets>(HalfSize(m_extent));
    }
    const auto size = m_ao->raw.size;
    const glm::vec3 depthAndRadius{projection[2][2], projection[3][2], settings.radius};
    BeginFullscreen(fullscreenVao);
    m_ao->raw.Bind();
    glBindTextureUnit(13, geometry.NormalTexture());
    glBindTextureUnit(15, geometry.DepthTexture());
    glBindTextureUnit(0, m_noise.Id());
    m_ssao.Use();
    m_ssao.SetMat4("uProjection", projection);
    m_ssao.SetMat4("uInvProj", glm::inverse(projection));
    m_ssao.SetMat3("uViewRotation", glm::mat3(view));
    m_ssao.SetVec3("uDepthAndRadius", depthAndRadius);
    m_ssao.SetVec3("uSizeAndBias", {static_cast<float>(size.x), static_cast<float>(size.y), settings.bias});
    m_ssao.SetInt("uSampleCount", settings.sampleCount);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    m_bilateral.Use();
    m_bilateral.SetVec3("uDepthAndRadius", depthAndRadius);
    m_ao->horizontal.Bind();
    m_bilateral.SetInt("uVertical", 0);
    glBindTextureUnit(0, m_ao->raw.color.Id());
    glDrawArrays(GL_TRIANGLES, 0, 3);
    m_ao->filtered.Bind();
    m_bilateral.SetInt("uVertical", 1);
    glBindTextureUnit(0, m_ao->horizontal.color.Id());
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindTextureUnit(0, 0);
    glBindTextureUnit(13, 0);
    glBindTextureUnit(15, 0);
    glBindVertexArray(0);
    glViewport(0, 0, m_extent.x, m_extent.y);
}

void ScreenEffects::DrawSsgi(GLuint fullscreenVao, GLuint targetColorOnlyFbo, GLuint sceneColorCopy,
                             GLuint sceneDepthCopy, const GBuffer& geometry, const glm::mat4& view,
                             const glm::mat4& projection, const SsgiSettings& settings, bool useSsao) {
    if (m_extent.x <= 0 || m_extent.y <= 0 || !sceneColorCopy || !sceneDepthCopy) {
        return;
    }
    if (!m_gi) {
        m_gi = std::make_unique<HdrFilterTargets>(HalfSize(m_extent));
    }
    const auto setProjectionDepth = [&projection](const Shader& shader) {
        glUniform2f(glGetUniformLocation(shader.Id(), "uProjZ"), projection[2][2], projection[3][2]);
    };
    BeginFullscreen(fullscreenVao);
    geometry.BindSamples();
    glBindTextureUnit(15, sceneDepthCopy);
    glBindTextureUnit(0, sceneColorCopy);
    m_gi->raw.Bind();
    m_ssgi.Use();
    setProjectionDepth(m_ssgi);
    m_ssgi.SetMat4("uProjection", projection);
    m_ssgi.SetMat4("uInvProjection", glm::inverse(projection));
    m_ssgi.SetMat3("uViewRotation", glm::mat3(view));
    m_ssgi.SetInt("uRayCount", settings.rays);
    m_ssgi.SetInt("uStepCount", settings.steps);
    m_ssgi.SetFloat("uMaxDistance", settings.distance);
    m_ssgi.SetFloat("uThickness", settings.thickness);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    m_ssgiBilateral.Use();
    setProjectionDepth(m_ssgiBilateral);
    m_gi->horizontal.Bind();
    m_ssgiBilateral.SetInt("uVertical", 0);
    glBindTextureUnit(0, m_gi->raw.color.Id());
    glDrawArrays(GL_TRIANGLES, 0, 3);
    m_gi->filtered.Bind();
    m_ssgiBilateral.SetInt("uVertical", 1);
    glBindTextureUnit(0, m_gi->horizontal.color.Id());
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindFramebuffer(GL_FRAMEBUFFER, targetColorOnlyFbo);
    glViewport(0, 0, m_extent.x, m_extent.y);
    if (!settings.viewOnly) {
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFunc(GL_ONE, GL_ONE);
    }
    m_ssgiComposite.Use();
    setProjectionDepth(m_ssgiComposite);
    m_ssgiComposite.SetFloat("uSsgiIntensity", settings.intensity);
    m_ssgiComposite.SetInt("uViewOnly", settings.viewOnly);
    const GLuint contactAo = useSsao ? SsaoTexture(false) : 0;
    m_ssgiComposite.SetInt("uUseSsao", contactAo != 0);
    glBindTextureUnit(11, contactAo);
    glBindTextureUnit(0, m_gi->filtered.color.Id());
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisable(GL_BLEND);
    glBindTextureUnit(0, 0);
    glBindTextureUnit(11, 0);
    geometry.UnbindSamples();
    glBindVertexArray(0);
}

void ScreenEffects::DrawVolumetric(GLuint fullscreenVao, GLuint targetColorOnlyFbo, GLuint sceneDepthCopy,
                                   const glm::mat4& viewProjection, const glm::mat4& projection,
                                   const glm::vec3& eye, int lightCount, float time, glm::vec2 windDir,
                                   float envDensityScale, bool darknessMode,
                                   const VolumetricSettings& settings,
                                   const SpotShadowAtlas* spotShadows, const SpotShadowSettings& spotSettings) {
    if (m_extent.x <= 0 || m_extent.y <= 0 || targetColorOnlyFbo == 0 || sceneDepthCopy == 0) {
        return;
    }
    if (!m_vol) {
        m_vol = std::make_unique<HdrFilterTargets>(HalfSize(m_extent));
    }
    const auto halfSize = m_vol->raw.size;
    BeginFullscreen(fullscreenVao);
    glBindTextureUnit(15, sceneDepthCopy);

    // 1. Half-resolution volumetric raymarching.
    m_vol->raw.Bind();
    m_volumetric.Use();
    m_volumetric.SetMat4("uInvViewProj", glm::inverse(viewProjection));
    m_volumetric.SetVec3("uEye", eye);
    glUniform2f(glGetUniformLocation(m_volumetric.Id(), "uHalfExtent"),
                static_cast<float>(halfSize.x), static_cast<float>(halfSize.y));
    m_volumetric.SetInt("uLightCount", lightCount);
    m_volumetric.SetFloat("uTime", time);
    glUniform2f(glGetUniformLocation(m_volumetric.Id(), "uWindDir"), windDir.x, windDir.y);
    m_volumetric.SetInt("uSteps", settings.steps);
    m_volumetric.SetFloat("uDensity", settings.density);
    m_volumetric.SetFloat("uAnisotropy", settings.anisotropy);
    m_volumetric.SetFloat("uIntensity", settings.intensity);
    m_volumetric.SetFloat("uNoiseStrength", settings.noiseStrength);
    m_volumetric.SetFloat("uMaxDistance", settings.maxDistance);
    m_volumetric.SetFloat("uEnvDensityScale", envDensityScale);
    m_volumetric.SetInt("uDarknessMode", darknessMode);
    m_volumetric.SetInt("uVolumetricShadows", spotShadows != nullptr && spotSettings.enabled && spotSettings.volumetricShadows);
    if (spotShadows != nullptr) {
        spotShadows->BindForSampling(m_volumetric, 10, spotSettings);
    } else {
        m_volumetric.SetInt("uSpotShadowsEnabled", 0);
    }
    glDrawArrays(GL_TRIANGLES, 0, 3);
    if (spotShadows != nullptr) {
        glBindTextureUnit(10, 0);
    }

    // 2. Separable depth-aware bilateral blur to eliminate IGN jitter noise while preserving silhouettes.
    m_volumetricBilateral.Use();
    glUniform2f(glGetUniformLocation(m_volumetricBilateral.Id(), "uProjZ"),
                projection[2][2], projection[3][2]);
    m_vol->horizontal.Bind();
    m_volumetricBilateral.SetInt("uVertical", 0);
    glBindTextureUnit(0, m_vol->raw.color.Id());
    glDrawArrays(GL_TRIANGLES, 0, 3);

    m_vol->filtered.Bind();
    m_volumetricBilateral.SetInt("uVertical", 1);
    glBindTextureUnit(0, m_vol->horizontal.color.Id());
    glDrawArrays(GL_TRIANGLES, 0, 3);

    // 3. Depth-aware bilateral upsample & additive HDR composite (or pure View Volumetric Only).
    glBindFramebuffer(GL_FRAMEBUFFER, targetColorOnlyFbo);
    glViewport(0, 0, m_extent.x, m_extent.y);
    if (!settings.viewOnly) {
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFunc(GL_ONE, GL_ONE);
    } else {
        glDisable(GL_BLEND);
    }
    m_volumetricComposite.Use();
    glUniform2f(glGetUniformLocation(m_volumetricComposite.Id(), "uProjZ"),
                projection[2][2], projection[3][2]);
    glBindTextureUnit(0, m_vol->filtered.color.Id());
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glDisable(GL_BLEND);
    glBindTextureUnit(0, 0);
    glBindTextureUnit(15, 0);
    glBindVertexArray(0);
}

void ScreenEffects::DrawFroxelVolumetric(GLuint fullscreenVao, GLuint targetColorOnlyFbo, GLuint sceneDepthCopy,
                                         const FroxelParams& params, const VolumetricSettings& settings) {
    if (m_extent.x <= 0 || m_extent.y <= 0 || sceneDepthCopy == 0) {
        return;
    }
    if (m_froxelIntegrated == 0) {
        m_froxelInject[0] = CreateFroxelTexture3D();
        m_froxelInject[1] = CreateFroxelTexture3D();
        m_froxelIntegrated = CreateFroxelTexture3D();
        m_froxelCurr = 0;
        m_froxelHistoryValid = false;
    }
    if (params.resetHistory) {
        m_froxelHistoryValid = false;
    }

    const int next = 1 - m_froxelCurr;
    const bool useTemporal = settings.temporalReprojection && m_froxelHistoryValid;

    // Pass 1: Inject participating medium density, CSM sun god-rays, Spot Shadow Atlas beams & temporal reprojection.
    m_froxelInjectShader.Use();
    if (params.shadowMap && params.shadowSettings) {
        params.shadowMap->ConfigureLighting(m_froxelInjectShader, *params.shadowSettings);
    } else {
        m_froxelInjectShader.SetInt("uShadows", 0);
        m_froxelInjectShader.SetInt("uUseCascades", 0);
        m_froxelInjectShader.SetVec3("uLightDirection", {0.0F, 1.0F, 0.0F});
    }
    if (params.spotShadows && params.spotSettings) {
        params.spotShadows->BindForSampling(m_froxelInjectShader, 10, *params.spotSettings);
    } else {
        m_froxelInjectShader.SetInt("uSpotShadowsEnabled", 0);
    }
    m_froxelInjectShader.SetInt("uLightCount", params.lightCount);
    m_froxelInjectShader.SetMat4("uInvProj", glm::inverse(params.projection));
    m_froxelInjectShader.SetMat4("uInvView", glm::inverse(params.view));
    m_froxelInjectShader.SetMat4("uPrevView", params.prevView);
    m_froxelInjectShader.SetMat4("uPrevProj", params.prevProjection);
    m_froxelInjectShader.SetVec3("uEye", params.eye);
    m_froxelInjectShader.SetFloat("uTime", params.time);
    glUniform2f(glGetUniformLocation(m_froxelInjectShader.Id(), "uWindDir"), params.windDir.x, params.windDir.y);
    m_froxelInjectShader.SetFloat("uBaseDensity", params.baseDensity);
    m_froxelInjectShader.SetFloat("uHeightFalloff", settings.heightFalloff);
    m_froxelInjectShader.SetFloat("uAnisotropy", settings.anisotropy);
    m_froxelInjectShader.SetFloat("uNoiseStrength", settings.noiseStrength);
    m_froxelInjectShader.SetVec3("uSunRadiance", params.sunRadiance);
    m_froxelInjectShader.SetVec3("uAmbientScattering", params.ambientScattering);
    m_froxelInjectShader.SetInt("uSunGodRays", settings.sunGodRays ? 1 : 0);
    m_froxelInjectShader.SetInt("uSpotShadowBeams", settings.spotShadowBeams ? 1 : 0);
    m_froxelInjectShader.SetInt("uDarknessMode", params.darknessMode ? 1 : 0);
    const bool volShadows = params.spotShadows && params.spotSettings &&
                            params.spotSettings->enabled && params.spotSettings->volumetricShadows;
    m_froxelInjectShader.SetInt("uVolumetricShadows", volShadows ? 1 : 0);
    m_froxelInjectShader.SetInt("uTemporalValid", useTemporal ? 1 : 0);
    m_froxelInjectShader.SetFloat("uTemporalWeight", settings.temporalWeight);
    glUniform1ui(glGetUniformLocation(m_froxelInjectShader.Id(), "uJitterFrame"), m_froxelJitterFrame);
    m_froxelInjectShader.SetInt("uJitterActive", params.advanceJitter ? 1 : 0);

    glBindImageTexture(0, m_froxelInject[next], 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    glBindTextureUnit(6, m_froxelInject[m_froxelCurr]);
    glDispatchCompute((kFroxelW + 7) / 8, (kFroxelH + 7) / 8, kFroxelD);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);

    glBindTextureUnit(2, 0);
    glBindTextureUnit(3, 0);
    glBindTextureUnit(6, 0);
    glBindTextureUnit(10, 0);

    // Pass 2: Front-to-back analytic Beer-Lambert integration across all 64 exponential depth slices.
    m_froxelIntegrateShader.Use();
    glBindTextureUnit(0, m_froxelInject[next]);
    glBindImageTexture(1, m_froxelIntegrated, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    glDispatchCompute((kFroxelW + 7) / 8, (kFroxelH + 7) / 8, 1);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
    glBindTextureUnit(0, 0);

    // Pass 3: Single hardware trilinear lookup & in-place blend (GL_ONE, GL_SRC_ALPHA) into HDR scene color.
    BeginFullscreen(fullscreenVao);
    glBindFramebuffer(GL_FRAMEBUFFER, targetColorOnlyFbo);
    glViewport(0, 0, m_extent.x, m_extent.y);
    if (!settings.viewOnly) {
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFunc(GL_ONE, GL_SRC_ALPHA);
    }
    m_froxelApplyShader.Use();
    glUniform2f(glGetUniformLocation(m_froxelApplyShader.Id(), "uProjZ"),
                params.projection[2][2], params.projection[3][2]);
    m_froxelApplyShader.SetFloat("uIntensity", settings.intensity);
    m_froxelApplyShader.SetInt("uViewOnly", settings.viewOnly ? 1 : 0);
    glBindTextureUnit(0, m_froxelIntegrated);
    glBindTextureUnit(15, sceneDepthCopy);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glDisable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindTextureUnit(0, 0);
    glBindTextureUnit(15, 0);
    glBindVertexArray(0);

    m_froxelCurr = next;
    m_froxelHistoryValid = true;
    if (params.advanceJitter) {
        m_froxelJitterFrame = (m_froxelJitterFrame + 1U) % 64U;
    }
}

void ScreenEffects::DrawDof(GLuint fullscreenVao, GLuint targetColorOnlyFbo, GLuint hdrColorCopy,
                            GLuint sceneDepthCopy, const glm::mat4& projection, float focusDistance,
                            float intensity, const DofSettings& settings) {
    if (m_extent.x <= 0 || m_extent.y <= 0 || targetColorOnlyFbo == 0 || hdrColorCopy == 0 || sceneDepthCopy == 0) {
        return;
    }
    BeginFullscreen(fullscreenVao);
    glBindFramebuffer(GL_FRAMEBUFFER, targetColorOnlyFbo);
    glViewport(0, 0, m_extent.x, m_extent.y);
    m_dof.Use();
    glUniform2f(glGetUniformLocation(m_dof.Id(), "uProjZ"), projection[2][2], projection[3][2]);
    glUniform2f(glGetUniformLocation(m_dof.Id(), "uExtent"),
                static_cast<float>(m_extent.x), static_cast<float>(m_extent.y));
    m_dof.SetFloat("uFocusDistance", focusDistance);
    m_dof.SetFloat("uFocusRange", settings.focusRange);
    m_dof.SetFloat("uAperture", settings.aperture);
    m_dof.SetFloat("uMaxBlurPx", settings.maxBlurPx);
    m_dof.SetInt("uSampleCount", settings.sampleCount);
    m_dof.SetInt("uDofMode", static_cast<int>(settings.mode));
    m_dof.SetFloat("uIntensity", intensity);
    m_dof.SetInt("uViewCoC", settings.viewCoC);
    glBindTextureUnit(0, hdrColorCopy);
    glBindTextureUnit(15, sceneDepthCopy);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindTextureUnit(0, 0);
    glBindTextureUnit(15, 0);
    glBindVertexArray(0);
}

ScreenEffects::TaaHistory::TaaHistory(glm::ivec2 size)
    : color(size.x, size.y, GL_RGBA16F, GL_LINEAR),
      depth(size.x, size.y, GL_R32F, GL_NEAREST),
      framebuffer(std::array<GLuint, 2>{color.Id(), depth.Id()}) {}

GLuint ScreenEffects::DrawTaa(GLuint fullscreenVao, GLuint currentHdrColor, GLuint velocityTexture,
                              GLuint sceneDepthCopy, const glm::mat4& invCurrViewProj,
                              const glm::mat4& prevViewProj, GLuint reactiveMask, glm::vec2 projectionZ,
                              glm::vec2 historyUvOffset, glm::vec2 currJitter, bool resetHistory, bool waterActive,
                              const TaaSettings& settings) {
    if (m_extent.x <= 0 || m_extent.y <= 0 || currentHdrColor == 0 || velocityTexture == 0 || sceneDepthCopy == 0) {
        return 0;
    }
    if (!m_taaHistory[0]) {
        m_taaHistory[0] = std::make_unique<TaaHistory>(m_extent);
        m_taaHistory[1] = std::make_unique<TaaHistory>(m_extent);
        m_taaCurr = 0;
        m_taaHistoryValid = false;
    }
    const bool rejectHistory = settings.temporalRejection || settings.viewRejection;
    if (resetHistory || settings.viewVelocity || rejectHistory != m_lastTemporalRejection) {
        m_taaHistoryValid = false;
    }
    m_lastTemporalRejection = rejectHistory;
    const int next = 1 - m_taaCurr;
    BeginFullscreen(fullscreenVao);
    const GLuint fbo = m_taaHistory[next]->framebuffer.Id();
    if (settings.viewRejection && !m_taaDebug) {
        m_taaDebug = std::make_unique<Texture2D>(m_extent.x, m_extent.y, GL_RGBA16F, GL_NEAREST);
    }
    constexpr GLenum outputs[]{GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2};
    if (settings.viewRejection) {
        glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT2, m_taaDebug->Id(), 0);
    }
    glNamedFramebufferDrawBuffers(fbo, settings.viewRejection ? 3 : (rejectHistory ? 2 : 1), outputs);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, m_extent.x, m_extent.y);
    m_taa.Use();
    glUniform2f(glGetUniformLocation(m_taa.Id(), "uExtent"),
                static_cast<float>(m_extent.x), static_cast<float>(m_extent.y));
    m_taa.SetMat4("uInvCurrViewProj", invCurrViewProj);
    m_taa.SetMat4("uPrevViewProj", prevViewProj);
    m_taa.SetFloat("uFeedback", settings.feedback);
    m_taa.SetFloat("uGamma", settings.varianceGamma);
    m_taa.SetFloat("uSharpness", settings.sharpness);
    m_taa.SetInt("uHistoryValid", m_taaHistoryValid && !settings.viewVelocity);
    m_taa.SetInt("uViewVelocity", settings.viewVelocity);
    m_taa.SetInt("uWaterActive", waterActive);
    m_taa.SetInt("uTemporalRejection", rejectHistory);
    m_taa.SetFloat("uReactiveScale", settings.reactiveScale);
    m_taa.SetFloat("uDisocclusionScale", settings.disocclusionScale);
    glUniform2f(glGetUniformLocation(m_taa.Id(), "uProjectionZ"), projectionZ.x, projectionZ.y);
    glUniform2f(glGetUniformLocation(m_taa.Id(), "uHistoryUvOffset"), historyUvOffset.x, historyUvOffset.y);
    glUniform2f(glGetUniformLocation(m_taa.Id(), "uCurrJitter"), currJitter.x, currJitter.y);
    glBindTextureUnit(3, reactiveMask);
    glBindTextureUnit(4, m_taaHistory[m_taaCurr]->depth.Id());
    glBindTextureUnit(0, currentHdrColor);
    glBindTextureUnit(1, m_taaHistory[m_taaCurr]->color.Id());
    glBindTextureUnit(2, velocityTexture);
    glBindTextureUnit(15, sceneDepthCopy);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindTextureUnit(0, 0);
    glBindTextureUnit(1, 0);
    glBindTextureUnit(2, 0);
    glBindTextureUnit(3, 0);
    glBindTextureUnit(4, 0);
    glBindTextureUnit(15, 0);
    glBindVertexArray(0);
    if (settings.viewRejection) {
        glNamedFramebufferDrawBuffers(fbo, 2, outputs);
        glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT2, 0, 0);
    }

    if (!settings.viewVelocity) {
        m_taaCurr = next;
        m_taaHistoryValid = true;
    }
    return settings.viewRejection ? m_taaDebug->Id() : m_taaHistory[next]->color.Id();
}

void ScreenEffects::DrawMotionBlur(GLuint fullscreenVao, GLuint targetColorOnlyFbo, GLuint hdrColorCopy,
                                   GLuint velocityTexture, GLuint sceneDepthCopy, const glm::mat4& projection,
                                   const glm::mat4& invCurrViewProj, const glm::mat4& prevViewProj,
                                   const MotionBlurSettings& settings) {
    if (m_extent.x <= 0 || m_extent.y <= 0 || hdrColorCopy == 0 || velocityTexture == 0 || sceneDepthCopy == 0) {
        return;
    }
    const glm::ivec2 tileExtent{
        std::max(1, (m_extent.x + kMotionBlurTileSize - 1) / kMotionBlurTileSize),
        std::max(1, (m_extent.y + kMotionBlurTileSize - 1) / kMotionBlurTileSize),
    };
    if (!m_mbTileTarget || m_mbTileTarget->size != tileExtent) {
        m_mbTileTarget = std::make_unique<Target>(tileExtent, GL_RG16F, GL_NEAREST);
        m_mbNeighborTarget = std::make_unique<Target>(tileExtent, GL_RG16F, GL_NEAREST);
    }

    BeginFullscreen(fullscreenVao);

    // 1) Tile-Max Velocity
    m_mbTileTarget->Bind();
    m_mbTileMax.Use();
    glUniform2i(glGetUniformLocation(m_mbTileMax.Id(), "uFullExtent"), m_extent.x, m_extent.y);
    m_mbTileMax.SetInt("uTileSize", kMotionBlurTileSize);
    m_mbTileMax.SetMat4("uInvCurrViewProj", invCurrViewProj);
    m_mbTileMax.SetMat4("uPrevViewProj", prevViewProj);
    glBindTextureUnit(0, velocityTexture);
    glBindTextureUnit(1, sceneDepthCopy);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    // 2) Neighbor-Max Velocity (3x3 dilation)
    m_mbNeighborTarget->Bind();
    m_mbNeighborMax.Use();
    glUniform2i(glGetUniformLocation(m_mbNeighborMax.Id(), "uTileExtent"), tileExtent.x, tileExtent.y);
    glBindTextureUnit(0, m_mbTileTarget->color.Id());
    glDrawArrays(GL_TRIANGLES, 0, 3);

    // 3) McGuire (2012) Velocity Reconstruction into targetColorOnlyFbo
    glBindFramebuffer(GL_FRAMEBUFFER, targetColorOnlyFbo);
    glViewport(0, 0, m_extent.x, m_extent.y);
    m_mbReconstruct.Use();
    glUniform2i(glGetUniformLocation(m_mbReconstruct.Id(), "uFullExtent"), m_extent.x, m_extent.y);
    glUniform2i(glGetUniformLocation(m_mbReconstruct.Id(), "uTileExtent"), tileExtent.x, tileExtent.y);
    m_mbReconstruct.SetInt("uTileSize", kMotionBlurTileSize);
    m_mbReconstruct.SetFloat("uShutterStrength", settings.shutterStrength);
    m_mbReconstruct.SetFloat("uMaxBlurPx", std::clamp(settings.maxBlurPx, 4.0F, 24.0F));
    m_mbReconstruct.SetInt("uSampleCount", std::clamp(settings.sampleCount, 3, 15));
    glUniform2f(glGetUniformLocation(m_mbReconstruct.Id(), "uProjZ"), projection[2][2], projection[3][2]);
    m_mbReconstruct.SetMat4("uInvCurrViewProj", invCurrViewProj);
    m_mbReconstruct.SetMat4("uPrevViewProj", prevViewProj);
    m_mbReconstruct.SetInt("uViewTileVelocity", settings.viewTileVelocity ? 1 : 0);
    glBindTextureUnit(0, hdrColorCopy);
    glBindTextureUnit(1, velocityTexture);
    glBindTextureUnit(2, m_mbNeighborTarget->color.Id());
    glBindTextureUnit(3, sceneDepthCopy);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindTextureUnit(0, 0);
    glBindTextureUnit(1, 0);
    glBindTextureUnit(2, 0);
    glBindTextureUnit(3, 0);
    glBindVertexArray(0);
}

void ScreenEffects::UpdateAutoExposure(GLuint hdrColor, float deltaSeconds, bool reset,
                                       const AutoExposureSettings& settings) {
    if (m_extent.x <= 0 || m_extent.y <= 0 || hdrColor == 0 || m_histBuffer == 0 || m_exposureBuffer == 0) {
        return;
    }
    // Zero-stall readback of previous frame's adapted exposure before dispatching this frame's compute pass.
    std::array<float, 4> prevState{0.18F, 1.0F, 1.0F, 0.0F};
    glGetNamedBufferSubData(m_exposureBuffer, 0, static_cast<GLsizeiptr>(prevState.size() * sizeof(float)),
                            prevState.data());
    m_adaptedLum = prevState[0];
    m_adaptedExposure = prevState[1];
    m_targetExposure = prevState[2];

    const std::uint32_t zero = 0U;
    glClearNamedBufferData(m_histBuffer, GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, &zero);

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, m_histBuffer);
    glBindTextureUnit(0, hdrColor);
    m_lumHistogram.Use();
    glUniform2i(glGetUniformLocation(m_lumHistogram.Id(), "uExtent"), m_extent.x, m_extent.y);
    m_lumHistogram.SetFloat("uMinLogLum", settings.minLogLum);
    m_lumHistogram.SetFloat("uMaxLogLum", settings.maxLogLum);
    const GLuint groupsX = static_cast<GLuint>((m_extent.x + 15) / 16);
    const GLuint groupsY = static_cast<GLuint>((m_extent.y + 15) / 16);
    glDispatchCompute(groupsX, groupsY, 1U);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 6, m_exposureBuffer);
    m_lumAdapt.Use();
    m_lumAdapt.SetFloat("uMinLogLum", settings.minLogLum);
    m_lumAdapt.SetFloat("uMaxLogLum", settings.maxLogLum);
    m_lumAdapt.SetFloat("uKeyValue", settings.keyValue);
    m_lumAdapt.SetFloat("uEvBias", settings.evBias);
    m_lumAdapt.SetFloat("uAdaptSpeed", settings.adaptSpeed);
    m_lumAdapt.SetFloat("uMinExposure", settings.minExposure);
    m_lumAdapt.SetFloat("uMaxExposure", settings.maxExposure);
    m_lumAdapt.SetFloat("uDeltaSeconds", std::max(deltaSeconds, 0.0F));
    m_lumAdapt.SetInt("uReset", reset ? 1 : 0);
    glDispatchCompute(1U, 1U, 1U);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);

    glBindTextureUnit(0, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 6, 0);
    glUseProgram(0);
}

GLuint ScreenEffects::LutTexture(int envIndex) const {
    const int clamped = std::clamp(envIndex, 0, static_cast<int>(m_luts.size()) - 1);
    return m_luts[static_cast<std::size_t>(clamped)];
}

GLuint ScreenEffects::SsaoTexture(bool raw) const {
    return m_ao ? (raw ? m_ao->raw.color.Id() : m_ao->filtered.color.Id()) : 0;
}
