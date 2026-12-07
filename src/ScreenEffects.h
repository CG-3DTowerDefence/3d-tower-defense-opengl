#pragma once

#include "RenderTargets.h"
#include "Shader.h"

#include <array>
#include <memory>

struct BloomSettings {
    bool enabled = false;
    bool only = false;
    float threshold = 0.90F;
    float knee = 0.45F;
    float intensity = 0.12F;
    float radius = 1.0F;
};

enum class SsaoView { Final, Raw, Filtered };

struct SsaoSettings {
    bool enabled = false;
    SsaoView view = SsaoView::Final;
    float radius = 0.85F;
    float bias = 0.035F;
    float power = 1.6F;
};

class ScreenEffects {
public:
    explicit ScreenEffects(const std::filesystem::path& shaderDir);
    void Resize(glm::ivec2 extent);
    void DrawBloom(GLuint fullscreenVao, GLuint hdrColor, const BloomSettings& settings);
    void DrawSsao(GLuint fullscreenVao, const GBuffer& geometry, const glm::mat4& view,
                  const glm::mat4& projection, const SsaoSettings& settings);

    GLuint BloomTexture() const { return m_bloom[0] ? m_bloom[0]->color.Id() : 0; }
    GLuint SsaoTexture(bool raw) const;

private:
    static constexpr std::size_t kBloomLevels = 6;

    struct Target {
        Target(glm::ivec2 extent, GLenum format, GLint filter);
        void Bind() const;
        glm::ivec2 size;
        Texture2D color;
        Framebuffer framebuffer;
    };
    struct SsaoTargets {
        explicit SsaoTargets(glm::ivec2 extent);
        Target raw;
        Target horizontal;
        Target filtered;
    };

    Shader m_downsample;
    Shader m_upsample;
    Shader m_ssao;
    Shader m_bilateral;
    Texture2D m_noise;
    glm::ivec2 m_extent{0};
    std::array<std::unique_ptr<Target>, kBloomLevels> m_bloom;
    std::unique_ptr<SsaoTargets> m_ao;
};
