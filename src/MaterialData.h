#pragma once

#include <glm/glm.hpp>

#include <array>
#include <cstddef>
#include <string>
#include <vector>

enum MaterialChannel : std::size_t { BaseColor, MetallicRoughness, NormalMap, Occlusion, Emissive, MaterialChannels };

struct MaterialImage {
    std::string uri;
    std::vector<unsigned char> embedded;
};

struct MaterialTexture {
    int image = -1;
    int minFilter = 0;
    int magFilter = 0;
    int wrapS = 10497; // glTF REPEAT
    int wrapT = 10497;
};

struct MaterialFactors {
    glm::vec4 baseColor{1.0F};
    glm::vec3 emission{0.0F};
    glm::vec3 emissiveColor{0.0F};
    float emissiveStrength = 1.0F;
    float metallic = 1.0F;
    float roughness = 1.0F;
    float normalScale = 1.0F;
    float occlusionStrength = 1.0F;
    float alphaCutoff = -1.0F;
};

struct MaterialPart {
    std::size_t firstIndex = 0;
    std::size_t indexCount = 0;
    MaterialFactors factors;
    std::array<MaterialTexture, MaterialChannels> textures;
};
