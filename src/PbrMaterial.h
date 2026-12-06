#pragma once

#include "ImageDecode.h"
#include "RenderTargets.h"
#include "Shader.h"

#include <memory>

struct PbrMaterial {
    MaterialFactors factors;
    std::array<GLuint, MaterialChannels> maps{};
};

enum class Surface { Earth, Stone, Metal, Box, Ice };

std::unique_ptr<Texture2D> UploadMaterialTexture(const DecodedImage<unsigned char>& image,
                                                  GLenum format, const MaterialTexture& sampler = {});

class MaterialLibrary {
public:
    MaterialLibrary();
    void Bind(const Shader& shader, const PbrMaterial& material) const;
    void Bind(const Shader& shader, Surface surface) const;

private:
    std::array<std::unique_ptr<Texture2D>, MaterialChannels> m_defaults;
    std::unique_ptr<Texture2D> m_stoneNormal;
    std::unique_ptr<Texture2D> m_stoneRoughness;
};
