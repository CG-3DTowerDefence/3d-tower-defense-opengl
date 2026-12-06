#pragma once

#include "RenderTargets.h"
#include "Shader.h"

#include <optional>

class IblEnvironment {
public:
    IblEnvironment(const std::filesystem::path& shaderDir, const std::filesystem::path& hdrPath);
    ~IblEnvironment();
    IblEnvironment(const IblEnvironment&) = delete;
    IblEnvironment& operator=(const IblEnvironment&) = delete;

    void BindLighting() const;
    void BindSky() const;
    void DrawTriangle() const;
    GLuint BrdfTexture() const { return m_lut.Id(); }
    bool ExternalHdr() const { return m_externalHdr; }
    const std::optional<double>& PrecomputeMilliseconds() const;

private:
    struct FullscreenVao {
        FullscreenVao();
        ~FullscreenVao();
        GLuint id = 0;
    };

    static constexpr int kSkySize = 512;
    static constexpr int kIrradianceSize = 32;
    static constexpr int kPrefilterSize = 128;
    static constexpr int kPrefilterLevels = 5;
    static constexpr int kLutSize = 512;

    void DrawFaces(const Framebuffer& target, const Cubemap& cube, const Shader& shader, int size, int mip) const;

    FullscreenVao m_triangle;
    Cubemap m_sky{kSkySize, 10};
    Cubemap m_irradiance{kIrradianceSize, 1};
    Cubemap m_prefiltered{kPrefilterSize, kPrefilterLevels};
    Texture2D m_lut{kLutSize, kLutSize, GL_RG16F, GL_LINEAR};
    GLuint m_precomputeQuery = 0;
    mutable std::optional<double> m_precomputeMs;
    bool m_externalHdr = false;
};
