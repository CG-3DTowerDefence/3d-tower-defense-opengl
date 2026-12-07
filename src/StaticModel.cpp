#include "StaticModel.h"

#include <cgltf.h>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>

namespace {

struct CgltfDeleter {
    void operator()(cgltf_data* data) const {
        if (data != nullptr) {
            cgltf_free(data);
        }
    }
};

glm::vec4 OrthogonalTangent(glm::vec3 normal) {
    const glm::vec3 n = glm::length(normal) > 1e-6F ? glm::normalize(normal) : glm::vec3{0.0F, 1.0F, 0.0F};
    const glm::vec3 axis = std::abs(n.y) < 0.9F ? glm::vec3{0.0F, 1.0F, 0.0F} : glm::vec3{1.0F, 0.0F, 0.0F};
    return glm::vec4{glm::normalize(glm::cross(axis, n)), 1.0F};
}

MaterialFactors ExtractFactors(const cgltf_material* mat) {
    MaterialFactors factors;
    factors.metallic = 0.0F;
    factors.roughness = 0.75F;
    if (mat == nullptr) {
        return factors;
    }
    if (mat->has_pbr_metallic_roughness) {
        const auto& pbr = mat->pbr_metallic_roughness;
        factors.baseColor = {pbr.base_color_factor[0], pbr.base_color_factor[1],
                             pbr.base_color_factor[2], pbr.base_color_factor[3]};
        factors.metallic = pbr.metallic_factor;
        factors.roughness = pbr.roughness_factor;
    }
    const float strength = mat->has_emissive_strength ? mat->emissive_strength.emissive_strength : 1.0F;
    factors.emission = glm::vec3{mat->emissive_factor[0], mat->emissive_factor[1], mat->emissive_factor[2]} * strength;
    factors.normalScale = mat->normal_texture.texture != nullptr ? mat->normal_texture.scale : 0.0F;
    factors.occlusionStrength = mat->occlusion_texture.texture != nullptr ? mat->occlusion_texture.scale : 1.0F;
    if (mat->alpha_mode == cgltf_alpha_mode_mask) {
        factors.alphaCutoff = mat->alpha_cutoff;
    }
    return factors;
}

} // namespace

bool StaticModel::Load(const std::filesystem::path& path, std::string& error) {
    m_vertices.clear();
    m_indices.clear();
    m_parts.clear();
    m_images.clear();
    m_boundsMin = glm::vec3{std::numeric_limits<float>::max()};
    m_boundsMax = glm::vec3{std::numeric_limits<float>::lowest()};

    cgltf_options options{};
    cgltf_data* raw = nullptr;
    const std::string pathStr = path.string();
    if (cgltf_parse_file(&options, pathStr.c_str(), &raw) != cgltf_result_success) {
        error = "Failed to parse static glTF: " + pathStr;
        return false;
    }
    std::unique_ptr<cgltf_data, CgltfDeleter> data(raw);
    if (cgltf_load_buffers(&options, data.get(), pathStr.c_str()) != cgltf_result_success) {
        error = "Failed to load static glTF buffers: " + pathStr;
        return false;
    }

    auto appendMesh = [&](const cgltf_mesh& mesh, const glm::mat4& world) {
        const glm::mat3 normalMat = glm::inverseTranspose(glm::mat3(world));
        for (cgltf_size p = 0; p < mesh.primitives_count; ++p) {
            const cgltf_primitive& prim = mesh.primitives[p];
            if (prim.type != cgltf_primitive_type_triangles) {
                continue;
            }
            const cgltf_accessor* posAcc = nullptr;
            const cgltf_accessor* normAcc = nullptr;
            const cgltf_accessor* uvAcc = nullptr;
            const cgltf_accessor* colAcc = nullptr;
            const cgltf_accessor* tanAcc = nullptr;
            for (cgltf_size a = 0; a < prim.attributes_count; ++a) {
                const cgltf_attribute& attr = prim.attributes[a];
                if (attr.type == cgltf_attribute_type_position) posAcc = attr.data;
                else if (attr.type == cgltf_attribute_type_normal) normAcc = attr.data;
                else if (attr.type == cgltf_attribute_type_texcoord && attr.index == 0) uvAcc = attr.data;
                else if (attr.type == cgltf_attribute_type_color && attr.index == 0) colAcc = attr.data;
                else if (attr.type == cgltf_attribute_type_tangent) tanAcc = attr.data;
            }
            if (posAcc == nullptr || posAcc->count == 0) {
                continue;
            }

            const std::uint32_t baseVertex = static_cast<std::uint32_t>(m_vertices.size());
            const std::size_t firstIndex = m_indices.size();

            for (cgltf_size i = 0; i < posAcc->count; ++i) {
                StaticVertex v;
                float pos[3]{0.0F, 0.0F, 0.0F};
                cgltf_accessor_read_float(posAcc, i, pos, 3);
                v.position = glm::vec3(world * glm::vec4(pos[0], pos[1], pos[2], 1.0F));
                m_boundsMin = glm::min(m_boundsMin, v.position);
                m_boundsMax = glm::max(m_boundsMax, v.position);

                if (normAcc != nullptr && i < normAcc->count) {
                    float n[3]{0.0F, 1.0F, 0.0F};
                    cgltf_accessor_read_float(normAcc, i, n, 3);
                    const glm::vec3 wn = normalMat * glm::vec3(n[0], n[1], n[2]);
                    v.normal = glm::length(wn) > 1e-6F ? glm::normalize(wn) : glm::vec3{0.0F, 1.0F, 0.0F};
                }
                if (uvAcc != nullptr && i < uvAcc->count) {
                    float uv[2]{0.0F, 0.0F};
                    cgltf_accessor_read_float(uvAcc, i, uv, 2);
                    v.uv = {uv[0], uv[1]};
                }
                if (colAcc != nullptr && i < colAcc->count) {
                    float c[4]{1.0F, 1.0F, 1.0F, 1.0F};
                    cgltf_accessor_read_float(colAcc, i, c, 4);
                    v.color = {c[0], c[1], c[2]};
                }
                if (tanAcc != nullptr && i < tanAcc->count) {
                    float t[4]{1.0F, 0.0F, 0.0F, 1.0F};
                    cgltf_accessor_read_float(tanAcc, i, t, 4);
                    const glm::vec3 wt = glm::mat3(world) * glm::vec3(t[0], t[1], t[2]);
                    v.tangent = glm::length(wt) > 1e-6F
                        ? glm::vec4(glm::normalize(wt), t[3] < 0.0F ? -1.0F : 1.0F)
                        : OrthogonalTangent(v.normal);
                } else {
                    v.tangent = OrthogonalTangent(v.normal);
                }
                m_vertices.push_back(v);
            }

            if (prim.indices != nullptr) {
                for (cgltf_size i = 0; i < prim.indices->count; ++i) {
                    m_indices.push_back(baseVertex + static_cast<std::uint32_t>(cgltf_accessor_read_index(prim.indices, i)));
                }
            } else {
                for (cgltf_size i = 0; i < posAcc->count; ++i) {
                    m_indices.push_back(baseVertex + static_cast<std::uint32_t>(i));
                }
            }

            MaterialPart part;
            part.firstIndex = firstIndex;
            part.indexCount = m_indices.size() - firstIndex;
            part.factors = ExtractFactors(prim.material);
            if (part.indexCount > 0) {
                m_parts.push_back(part);
            }
        }
    };

    if (data->nodes_count > 0) {
        for (cgltf_size n = 0; n < data->nodes_count; ++n) {
            const cgltf_node& node = data->nodes[n];
            if (node.mesh == nullptr) {
                continue;
            }
            cgltf_float mat[16];
            cgltf_node_transform_world(&node, mat);
            appendMesh(*node.mesh, glm::make_mat4(mat));
        }
    } else {
        for (cgltf_size m = 0; m < data->meshes_count; ++m) {
            appendMesh(data->meshes[m], glm::mat4{1.0F});
        }
    }

    if (m_vertices.empty() || m_indices.empty() || m_parts.empty()) {
        error = "Static glTF contains no triangle geometry: " + pathStr;
        return false;
    }
    return true;
}
