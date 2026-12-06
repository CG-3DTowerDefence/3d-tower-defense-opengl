#include "PbrMaterial.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr GLuint kMaterialUnit = 7;
constexpr int kTileTextureSize = 128;
constexpr float kTau = 6.28318530718F;

float StoneHeight(float u, float v) {
    const float x = kTau * u;
    const float y = kTau * v;
    return 0.016F * std::sin(2.0F * x + std::cos(y)) * std::cos(3.0F * y + std::sin(x)) +
           0.004F * std::cos(5.0F * x + y) * std::sin(4.0F * y - 2.0F * x) +
           0.001F * std::sin(9.0F * x - 3.0F * y) * std::cos(7.0F * y + 2.0F * x);
}

unsigned char Byte(float value) {
    return static_cast<unsigned char>(std::lround(glm::clamp(value, 0.0F, 1.0F) * 255.0F));
}

} // namespace

std::unique_ptr<Texture2D> UploadMaterialTexture(const DecodedImage<unsigned char>& image,
                                                  GLenum format, const MaterialTexture& sampler) {
    if (!image) {
        return nullptr;
    }
    const int levels = 1 + static_cast<int>(std::log2(std::max(image.width, image.height)));
    auto texture = std::make_unique<Texture2D>(image.width, image.height, format, GL_LINEAR, levels);
    glTextureSubImage2D(texture->Id(), 0, 0, 0, image.width, image.height, GL_RGBA,
                        GL_UNSIGNED_BYTE, image.rgba.data());
    glTextureParameteri(texture->Id(), GL_TEXTURE_MIN_FILTER, sampler.minFilter ? sampler.minFilter : GL_LINEAR_MIPMAP_LINEAR);
    glTextureParameteri(texture->Id(), GL_TEXTURE_MAG_FILTER, sampler.magFilter ? sampler.magFilter : GL_LINEAR);
    glTextureParameteri(texture->Id(), GL_TEXTURE_WRAP_S, sampler.wrapS);
    glTextureParameteri(texture->Id(), GL_TEXTURE_WRAP_T, sampler.wrapT);
    if (levels > 1) {
        glGenerateTextureMipmap(texture->Id());
    }
    return texture;
}

MaterialLibrary::MaterialLibrary() {
    const DecodedImage<unsigned char> white{1, 1, {255, 255, 255, 255}};
    m_defaults[BaseColor] = UploadMaterialTexture(white, GL_SRGB8_ALPHA8);
    m_defaults[MetallicRoughness] = UploadMaterialTexture(white, GL_RGBA8);
    m_defaults[NormalMap] = UploadMaterialTexture({1, 1, {128, 128, 255, 255}}, GL_RGBA8);
    m_defaults[Occlusion] = UploadMaterialTexture(white, GL_RGBA8);
    m_defaults[Emissive] = UploadMaterialTexture({1, 1, {0, 0, 0, 255}}, GL_SRGB8_ALPHA8);

    const int size = kTileTextureSize;
    DecodedImage<unsigned char> normals{size, size, {}};
    DecodedImage<unsigned char> roughness{size, size, {}};
    normals.rgba.reserve(size * size * 4);
    roughness.rgba.reserve(size * size * 4);
    const float texel = 1.0F / size;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float u = x * texel;
            const float v = y * texel;
            const float du = (StoneHeight(u + texel, v) - StoneHeight(u - texel, v)) / (2.0F * texel);
            const float dv = (StoneHeight(u, v + texel) - StoneHeight(u, v - texel)) / (2.0F * texel);
            const auto n = glm::normalize(glm::vec3{-du, -dv, 1.0F});
            normals.rgba.insert(normals.rgba.end(), {Byte(n.x * 0.5F + 0.5F), Byte(n.y * 0.5F + 0.5F),
                                                   Byte(n.z * 0.5F + 0.5F), 255});
            const float r = 0.68F + 0.19F * std::cos(kTau * u * 2.0F) * std::sin(kTau * v * 3.0F);
            roughness.rgba.insert(roughness.rgba.end(), {255, Byte(r), 255, 255});
        }
    }
    m_stoneNormal = UploadMaterialTexture(normals, GL_RGBA8);
    m_stoneRoughness = UploadMaterialTexture(roughness, GL_RGBA8);
}

void MaterialLibrary::Bind(const Shader& shader, const PbrMaterial& material) const {
    const auto& f = material.factors;
    shader.SetVec4("uBaseColorFactor", f.baseColor);
    shader.SetVec4("uMaterialFactors", {f.metallic, f.roughness, material.maps[NormalMap] ? f.normalScale : 0.0F,
                                       f.occlusionStrength});
    shader.SetVec3("uEmissiveFactor", f.emission);
    shader.SetInt("uHasEmissiveTexture", material.maps[Emissive] != 0);
    shader.SetFloat("uAlphaCutoff", f.alphaCutoff);
    for (std::size_t i = 0; i < MaterialChannels; ++i) {
        glBindTextureUnit(kMaterialUnit + static_cast<GLuint>(i),
                          material.maps[i] ? material.maps[i] : m_defaults[i]->Id());
    }
}

void MaterialLibrary::Bind(const Shader& shader, Surface surface) const {
    PbrMaterial material;
    material.factors.metallic = 0.0F;
    switch (surface) {
        case Surface::Earth:
            material.maps[NormalMap] = m_stoneNormal->Id();
            material.maps[MetallicRoughness] = m_stoneRoughness->Id();
            break;
        case Surface::Stone:
            material.maps[NormalMap] = m_stoneNormal->Id();
            material.maps[MetallicRoughness] = m_stoneRoughness->Id();
            material.factors.roughness = 1.0F;
            material.factors.normalScale = 0.75F;
            break;
        case Surface::Metal:
            material.factors.metallic = 0.48F;
            material.factors.roughness = 0.34F;
            break;
        case Surface::Box: material.factors.roughness = 0.57F; break;
        case Surface::Ice: material.factors.roughness = 0.23F; break;
    }
    Bind(shader, material);
}
