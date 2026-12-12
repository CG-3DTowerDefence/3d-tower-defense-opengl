#include "StaticModel.h"

#include <cgltf.h>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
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

glm::vec3 StableNormal(const glm::vec3& n) {
    return glm::dot(n, n) > 1.0e-12F ? glm::normalize(n) : glm::vec3{0.0F, 1.0F, 0.0F};
}

glm::vec4 OrthogonalTangent(glm::vec3 normal) {
    const glm::vec3 n = StableNormal(normal);
    const glm::vec3 axis = std::abs(n.y) < 0.9F ? glm::vec3{0.0F, 1.0F, 0.0F} : glm::vec3{1.0F, 0.0F, 0.0F};
    return glm::vec4{glm::normalize(glm::cross(axis, n)), 1.0F};
}

MaterialTexture ReadTexture(const cgltf_data& data, const cgltf_texture_view& view) {
    MaterialTexture result;
    if (!view.texture || !view.texture->image) {
        return result;
    }
    result.image = static_cast<int>(view.texture->image - data.images);
    if (const auto* sampler = view.texture->sampler) {
        result.minFilter = sampler->min_filter;
        result.magFilter = sampler->mag_filter;
        result.wrapS = sampler->wrap_s;
        result.wrapT = sampler->wrap_t;
    }
    return result;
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
    factors.emissiveColor = {mat->emissive_factor[0], mat->emissive_factor[1], mat->emissive_factor[2]};
    factors.emissiveStrength = strength;
    factors.emission = factors.emissiveColor * strength;
    factors.normalScale = mat->normal_texture.texture != nullptr ? mat->normal_texture.scale : 0.0F;
    factors.occlusionStrength = mat->occlusion_texture.texture != nullptr ? mat->occlusion_texture.scale : 1.0F;
    if (mat->alpha_mode == cgltf_alpha_mode_mask) {
        factors.alphaCutoff = mat->alpha_cutoff;
    }
    return factors;
}

void GenerateStaticTangents(std::vector<StaticVertex>& vertices, const std::vector<std::uint32_t>& indices,
                            std::size_t firstVertex, std::size_t firstIndex) {
    const std::size_t count = vertices.size() - firstVertex;
    std::vector<glm::vec3> tangent(count, glm::vec3{0.0F});
    std::vector<glm::vec3> bitangent(count, glm::vec3{0.0F});
    for (std::size_t i = firstIndex; i + 2 < indices.size(); i += 3) {
        const auto a = indices[i];
        const auto b = indices[i + 1];
        const auto c = indices[i + 2];
        const glm::vec3 ab = vertices[b].position - vertices[a].position;
        const glm::vec3 ac = vertices[c].position - vertices[a].position;
        const glm::vec2 uvAb = vertices[b].uv - vertices[a].uv;
        const glm::vec2 uvAc = vertices[c].uv - vertices[a].uv;
        const float det = uvAb.x * uvAc.y - uvAb.y * uvAc.x;
        if (std::abs(det) <= 1.0e-8F) {
            continue;
        }
        const glm::vec3 t = (ab * uvAc.y - ac * uvAb.y) / det;
        const glm::vec3 bt = (ac * uvAb.x - ab * uvAc.x) / det;
        for (const auto index : {a, b, c}) {
            tangent[index - firstVertex] += t;
            bitangent[index - firstVertex] += bt;
        }
    }
    for (std::size_t i = 0; i < count; ++i) {
        auto& vertex = vertices[firstVertex + i];
        const glm::vec3 n = StableNormal(vertex.normal);
        glm::vec3 t = tangent[i] - n * glm::dot(n, tangent[i]);
        if (glm::dot(t, t) < 1.0e-12F) {
            const glm::vec3 axis = std::abs(n.y) < 0.9F ? glm::vec3{0.0F, 1.0F, 0.0F} : glm::vec3{1.0F, 0.0F, 0.0F};
            t = glm::cross(axis, n);
        }
        t = glm::normalize(t);
        const float w = glm::dot(glm::cross(n, t), bitangent[i]) < 0.0F ? -1.0F : 1.0F;
        vertex.tangent = {t, w};
    }
}

} // namespace

bool StaticModel::LoadImpl(const std::filesystem::path& path, std::string& error,
                           bool bakeNodeTransforms, std::vector<int>* partNodes) {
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

    // Extract embedded or external image payloads (matching SkinnedModel::Load).
    m_images.reserve(data->images_count);
    for (cgltf_size i = 0; i < data->images_count; ++i) {
        const cgltf_image& img = data->images[i];
        MaterialImage out;
        if (img.buffer_view != nullptr && img.buffer_view->buffer != nullptr &&
            img.buffer_view->buffer->data != nullptr && img.buffer_view->size > 0) {
            const auto* basePtr = static_cast<const unsigned char*>(img.buffer_view->buffer->data);
            const auto* start = basePtr + img.buffer_view->offset;
            out.embedded.assign(start, start + img.buffer_view->size);
        } else if (img.uri != nullptr) {
            out.uri = img.uri;
        }
        m_images.push_back(std::move(out));
    }

    auto appendMesh = [&](const cgltf_mesh& mesh, const glm::mat4& world, int nodeIndex) {
        const glm::mat3 linearWorld(world);
        const glm::mat3 normalMat = glm::inverseTranspose(linearWorld);
        const float handFlip = glm::determinant(linearWorld) < 0.0F ? -1.0F : 1.0F;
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
                    v.normal = StableNormal(normalMat * glm::vec3(n[0], n[1], n[2]));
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
                    glm::vec3 wt = linearWorld * glm::vec3(t[0], t[1], t[2]);
                    wt = wt - v.normal * glm::dot(v.normal, wt);
                    v.tangent = glm::dot(wt, wt) > 1.0e-12F
                        ? glm::vec4(glm::normalize(wt), (t[3] < 0.0F ? -1.0F : 1.0F) * handFlip)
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

            if (tanAcc == nullptr) {
                GenerateStaticTangents(m_vertices, m_indices, baseVertex, firstIndex);
            }

            MaterialPart part;
            part.firstIndex = firstIndex;
            part.indexCount = m_indices.size() - firstIndex;
            part.factors = ExtractFactors(prim.material);
            if (prim.material != nullptr) {
                const auto& mat = *prim.material;
                if (mat.has_pbr_metallic_roughness) {
                    part.textures[BaseColor] = ReadTexture(*data, mat.pbr_metallic_roughness.base_color_texture);
                    part.textures[MetallicRoughness] =
                        ReadTexture(*data, mat.pbr_metallic_roughness.metallic_roughness_texture);
                }
                part.textures[NormalMap] = ReadTexture(*data, mat.normal_texture);
                part.textures[Occlusion] = ReadTexture(*data, mat.occlusion_texture);
                part.textures[Emissive] = ReadTexture(*data, mat.emissive_texture);
            }
            if (part.indexCount > 0) {
                m_parts.push_back(part);
                if (partNodes != nullptr) {
                    partNodes->push_back(nodeIndex);
                }
            }
        }
    };

    if (data->nodes_count > 0) {
        for (cgltf_size n = 0; n < data->nodes_count; ++n) {
            const cgltf_node& node = data->nodes[n];
            if (node.mesh == nullptr) {
                continue;
            }
            glm::mat4 world{1.0F};
            if (bakeNodeTransforms) {
                cgltf_float mat[16];
                cgltf_node_transform_world(&node, mat);
                world = glm::make_mat4(mat);
            }
            appendMesh(*node.mesh, world, static_cast<int>(n));
        }
    } else {
        for (cgltf_size m = 0; m < data->meshes_count; ++m) {
            appendMesh(data->meshes[m], glm::mat4{1.0F}, -1);
        }
    }

    if (m_vertices.empty() || m_indices.empty() || m_parts.empty()) {
        error = "Static glTF contains no triangle geometry: " + pathStr;
        return false;
    }
    return true;
}

bool StaticModel::Load(const std::filesystem::path& path, std::string& error) {
    return LoadImpl(path, error, true, nullptr);
}

bool StaticModel::LoadLocal(const std::filesystem::path& path, std::string& error,
                            std::vector<int>& partNodes) {
    partNodes.clear();
    return LoadImpl(path, error, false, &partNodes);
}
