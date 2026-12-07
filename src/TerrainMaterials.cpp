#include "TerrainMaterials.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {

constexpr float kTau = 6.28318530718F;

unsigned char ByteLinear(float v) {
    return static_cast<unsigned char>(std::clamp(std::lround(glm::clamp(v, 0.0F, 1.0F) * 255.0F), 0L, 255L));
}

unsigned char ByteSrgb(float v) {
    const float c = glm::clamp(v, 0.0F, 1.0F);
    const float s = c <= 0.0031308F ? (12.92F * c) : (1.055F * std::pow(c, 1.0F / 2.4F) - 0.055F);
    return ByteLinear(s);
}

float Hash2(int ix, int iy, int seed) {
    std::uint32_t n = static_cast<std::uint32_t>(ix) * 374761393U +
                      static_cast<std::uint32_t>(iy) * 668265263U +
                      static_cast<std::uint32_t>(seed) * 1442695041U;
    n = (n ^ (n >> 13U)) * 1274126177U;
    return static_cast<float>((n ^ (n >> 16U)) & 0xFFFFU) / 65535.0F;
}

float TileValueNoise(float u, float v, int period, int seed) {
    const float fx = std::fmod(u * static_cast<float>(period), static_cast<float>(period));
    const float fy = std::fmod(v * static_cast<float>(period), static_cast<float>(period));
    const float px = fx < 0.0F ? fx + static_cast<float>(period) : fx;
    const float py = fy < 0.0F ? fy + static_cast<float>(period) : fy;
    const int x0 = static_cast<int>(std::floor(px)) % period;
    const int y0 = static_cast<int>(std::floor(py)) % period;
    const int x1 = (x0 + 1) % period;
    const int y1 = (y0 + 1) % period;
    const float tx = px - std::floor(px);
    const float ty = py - std::floor(py);
    const float sx = tx * tx * (3.0F - 2.0F * tx);
    const float sy = ty * ty * (3.0F - 2.0F * ty);
    const float a = Hash2(x0, y0, seed);
    const float b = Hash2(x1, y0, seed);
    const float c = Hash2(x0, y1, seed);
    const float d = Hash2(x1, y1, seed);
    return glm::mix(glm::mix(a, b, sx), glm::mix(c, d, sx), sy);
}

struct LayerBuffers {
    std::vector<unsigned char> baseColor;
    std::vector<unsigned char> normalHeight;
    std::vector<unsigned char> mr;
    std::vector<float> height;
};

LayerBuffers GenerateLayer(int layerIdx) {
    constexpr int N = TerrainMaterials::kSize;
    LayerBuffers out;
    out.baseColor.resize(static_cast<std::size_t>(N) * N * 4U);
    out.normalHeight.resize(static_cast<std::size_t>(N) * N * 4U);
    out.mr.resize(static_cast<std::size_t>(N) * N * 4U);
    out.height.resize(static_cast<std::size_t>(N) * N, 0.5F);

    // Keep the same Sobel kernel and use 45% of each original layer's gain.
    constexpr std::array<float, 4> kNormalGain{3.8F, 4.4F, 3.4F, 4.6F};
    const float normalStrength = kNormalGain[layerIdx] * 0.45F;
    const int seed = 101 + layerIdx * 113;

    for (int y = 0; y < N; ++y) {
        const float v = (static_cast<float>(y) + 0.5F) / static_cast<float>(N);
        for (int x = 0; x < N; ++x) {
            const float u = (static_cast<float>(x) + 0.5F) / static_cast<float>(N);
            const std::size_t idx = static_cast<std::size_t>(y) * N + x;
            const std::size_t o = idx * 4U;

            const float cloud = 0.72F * TileValueNoise(u, v, 3, seed) +
                                0.28F * TileValueNoise(u, v, 7, seed + 17);
            const float fine = TileValueNoise(u, v, 21, seed + 31);
            glm::vec3 col;
            float h;
            float ao;
            float rough;
            float metal = 0.0F;

            if (layerIdx == 0) {
                // One stone surface. The shader places the bevel at the actual board tile edge.
                col = glm::vec3{0.47F, 0.405F, 0.331F} * (0.94F + 0.10F * cloud + 0.02F * fine);
                h = 0.58F + 0.05F * cloud + 0.012F * fine;
                ao = 0.97F + 0.03F * cloud;
                rough = glm::mix(0.82F, 0.92F, cloud);
            } else if (layerIdx == 1) {
                // Packed soil with fine sand grains whose contrast drops out naturally in the mips.
                const float grain = TileValueNoise(u, v, 73, seed + 53);
                col = glm::vec3{0.353F, 0.286F, 0.209F} *
                      (0.92F + 0.10F * cloud + 0.035F * fine + 0.025F * grain);
                h = 0.48F + 0.035F * cloud + 0.010F * fine + 0.008F * grain;
                ao = 0.95F + 0.04F * cloud;
                rough = glm::mix(0.86F, 0.95F, 0.72F * cloud + 0.28F * fine);
            } else if (layerIdx == 2) {
                // Cast concrete with a faint, widely spaced formwork joint.
                const float joint = 1.0F - glm::smoothstep(0.004F, 0.025F, std::min(v, 1.0F - v));
                col = glm::vec3{0.271F, 0.251F, 0.226F} *
                      (0.96F + 0.065F * cloud + 0.016F * fine - 0.024F * joint);
                h = 0.55F + 0.03F * cloud + 0.012F * fine - 0.018F * joint;
                ao = 0.97F + 0.03F * cloud - 0.015F * joint;
                rough = glm::mix(0.65F, 0.78F, 0.80F * cloud + 0.20F * fine);
                metal = glm::mix(0.06F, 0.14F, cloud);
            } else {
                // Broad slate with faint meandering bedding lines and a matte finish.
                const float bands = std::sin(kTau * (u + 2.0F * v + 0.18F * cloud));
                const float lamina = glm::smoothstep(0.59F, 0.96F, bands);
                col = glm::vec3{0.173F, 0.167F, 0.164F} *
                      (0.93F + 0.10F * cloud + 0.035F * lamina);
                h = 0.51F + 0.038F * cloud + 0.018F * lamina;
                ao = 0.96F + 0.04F * cloud;
                rough = glm::mix(0.78F, 0.88F, cloud);
            }
            out.height[idx] = glm::clamp(h, 0.0F, 1.0F);
            out.baseColor[o + 0] = ByteSrgb(col.r);
            out.baseColor[o + 1] = ByteSrgb(col.g);
            out.baseColor[o + 2] = ByteSrgb(col.b);
            out.baseColor[o + 3] = 255;

            out.mr[o + 0] = ByteLinear(ao);
            out.mr[o + 1] = ByteLinear(rough);
            out.mr[o + 2] = ByteLinear(metal);
            out.mr[o + 3] = 255;
        }
    }

    // Tileable 3x3 Sobel tangent-space normal + linear height packed in Alpha.
    for (int y = 0; y < N; ++y) {
        const int ym = (y - 1 + N) % N;
        const int yp = (y + 1) % N;
        for (int x = 0; x < N; ++x) {
            const int xm = (x - 1 + N) % N;
            const int xp = (x + 1) % N;
            const auto hAt = [&](int px, int py) {
                return out.height[static_cast<std::size_t>(py) * N + px];
            };
            const float gx = ((hAt(xp, ym) + 2.0F * hAt(xp, y) + hAt(xp, yp)) -
                              (hAt(xm, ym) + 2.0F * hAt(xm, y) + hAt(xm, yp))) * normalStrength;
            const float gy = ((hAt(xm, yp) + 2.0F * hAt(x, yp) + hAt(xp, yp)) -
                              (hAt(xm, ym) + 2.0F * hAt(x, ym) + hAt(xp, ym))) * normalStrength;
            const glm::vec3 n = glm::normalize(glm::vec3{-gx, -gy, 1.0F});
            const std::size_t idx = static_cast<std::size_t>(y) * N + x;
            const std::size_t o = idx * 4U;
            out.normalHeight[o + 0] = ByteLinear(n.x * 0.5F + 0.5F);
            out.normalHeight[o + 1] = ByteLinear(n.y * 0.5F + 0.5F);
            out.normalHeight[o + 2] = ByteLinear(n.z * 0.5F + 0.5F);
            out.normalHeight[o + 3] = ByteLinear(out.height[idx]);
        }
    }
    return out;
}

GLuint CreateTerrainArray(GLenum internalFormat) {
    GLuint tex = 0;
    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &tex);
    glTextureStorage3D(tex, TerrainMaterials::kMipLevels, internalFormat,
                       TerrainMaterials::kSize, TerrainMaterials::kSize, TerrainMaterials::kLayers);
    glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_T, GL_REPEAT);
    return tex;
}

} // namespace

TerrainMaterials::TerrainMaterials() {
    m_baseColorArray = CreateTerrainArray(GL_SRGB8_ALPHA8);
    m_normalHeightArray = CreateTerrainArray(GL_RGBA8);
    m_mrArray = CreateTerrainArray(GL_RGBA8);

    for (int layer = 0; layer < kLayers; ++layer) {
        const LayerBuffers data = GenerateLayer(layer);
        glTextureSubImage3D(m_baseColorArray, 0, 0, 0, layer, kSize, kSize, 1,
                            GL_RGBA, GL_UNSIGNED_BYTE, data.baseColor.data());
        glTextureSubImage3D(m_normalHeightArray, 0, 0, 0, layer, kSize, kSize, 1,
                            GL_RGBA, GL_UNSIGNED_BYTE, data.normalHeight.data());
        glTextureSubImage3D(m_mrArray, 0, 0, 0, layer, kSize, kSize, 1,
                            GL_RGBA, GL_UNSIGNED_BYTE, data.mr.data());
    }

    glGenerateTextureMipmap(m_baseColorArray);
    glGenerateTextureMipmap(m_normalHeightArray);
    glGenerateTextureMipmap(m_mrArray);
}

TerrainMaterials::~TerrainMaterials() {
    if (m_baseColorArray != 0) glDeleteTextures(1, &m_baseColorArray);
    if (m_normalHeightArray != 0) glDeleteTextures(1, &m_normalHeightArray);
    if (m_mrArray != 0) glDeleteTextures(1, &m_mrArray);
}

void TerrainMaterials::Bind(GLuint baseUnit) const {
    glBindTextureUnit(baseUnit + 0U, m_baseColorArray);
    glBindTextureUnit(baseUnit + 1U, m_normalHeightArray);
    glBindTextureUnit(baseUnit + 2U, m_mrArray);
}

void TerrainMaterials::Unbind(GLuint baseUnit) {
    glBindTextureUnit(baseUnit + 0U, 0);
    glBindTextureUnit(baseUnit + 1U, 0);
    glBindTextureUnit(baseUnit + 2U, 0);
}
