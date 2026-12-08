#pragma once

#include "RenderTargets.h"
#include "Shader.h"

#include <array>
#include <memory>
#include <vector>

class DynamicLights;
class ShadowMap;
struct ShadowSettings;

enum class GiMode { Off, Ssgi, Vxgi };
enum class VxgiFilter { Isotropic, Directional };
enum class VxgiSlice { SharedBase, Isotropic, PositiveX, NegativeX, PositiveY, NegativeY, PositiveZ, NegativeZ };

// Step 16B reference fixture, in world units. The wall is one Mip 0 voxel thick.
namespace VxgiExperiment {
inline constexpr glm::vec3 WallMin{-0.75F, 0.0F, -2.5F};
inline constexpr glm::vec3 WallMax{-0.625F, 1.125F, -0.5F};
inline constexpr glm::vec3 FanBase{-1.70F, 0.0F, -1.5F};
inline constexpr glm::vec3 WallColor{0.37F, 0.36F, 0.33F};
}

struct VxgiSettings {
    VxgiFilter filter = VxgiFilter::Directional;
    VxgiSlice sliceSource = VxgiSlice::Isotropic;
    float diffuse = 0.85F;
    float specular = 0.12F;
    float distance = 4.5F;
    float normalOffset = 1.5F;
    bool viewOnly = false;
    bool thinWallExperiment = false;
    bool experimentSource = true;
    int slice = 8;
    int mip = 0;
};

class Vxgi {
public:
    explicit Vxgi(const std::filesystem::path& shaders);
    ~Vxgi();
    Vxgi(const Vxgi&) = delete;
    Vxgi& operator=(const Vxgi&) = delete;

    void ClearProxies() { m_proxies.clear(); }
    void AddProxy(glm::vec3 min, glm::vec3 max, glm::vec3 color, glm::vec3 emission = glm::vec3(0.0F), bool cylinder = false);
    void Inject(glm::vec3 origin, GLuint height, GLuint effects, GLuint terrainLayers, GLuint terrainColor,
                const glm::vec3& sun, const ShadowMap& shadows, const ShadowSettings& shadowSettings,
                const DynamicLights& lights, const VxgiSettings& settings, bool preview);
    void Trace(GLuint vao, GLuint colorFbo, const GBuffer& geometry, glm::ivec2 size,
               const glm::mat4& viewProjection, glm::vec3 eye, const VxgiSettings& settings);
    void Preview(const VxgiSettings& settings) const;
    GLuint SliceTexture() const { return m_slice.Id(); }
    bool Ready() const { return m_ready; }
    bool HasDirectionalMips() const { return m_directionalReady; }
    double TextureMiB() const;

private:
    struct alignas(16) Proxy {
        glm::vec4 minAndShape;
        glm::vec4 max;
        glm::vec4 color;
        glm::vec4 emission;
    };
    static_assert(sizeof(Proxy) == 64);
    struct TraceTarget {
        explicit TraceTarget(glm::ivec2 extent);
        glm::ivec2 size;
        Texture2D color;
        Framebuffer fbo;
    };

    void BuildDirectionalMips();

    Shader m_inject;
    Shader m_mipmap;
    Shader m_anisoMipmap;
    Shader m_trace;
    Shader m_upsample;
    Shader m_preview;
    Texture2D m_slice{256, 128, GL_RGBA8, GL_NEAREST};
    GLuint m_radiance = 0;
    std::array<GLuint, 6> m_vxgiAniso{};
    GLuint m_proxyBuffer = 0;
    GLuint m_columnBuffer = 0;
    bool m_ready = false;
    bool m_directionalReady = false;
    glm::vec3 m_origin{0.0F};
    std::vector<Proxy> m_proxies;
    std::vector<GLuint> m_columns;
    std::unique_ptr<TraceTarget> m_traceTarget;
};
