#include "ImageDecode.h"
#include "SkinnedModel.h"
#include "StaticModel.h"
#include "StaticRig.h"

#include <glm/glm.hpp>

#include <cmath>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void Expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++g_failures;
    }
}

bool MatrixFinite(const glm::mat4& matrix) {
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            if (!std::isfinite(matrix[column][row])) {
                return false;
            }
        }
    }
    return true;
}

template <typename ModelT>
bool HasValidTangentFrames(const ModelT& model) {
    for (const auto& vertex : model.Vertices()) {
        const glm::vec3 tangent{vertex.tangent};
        if (!std::isfinite(vertex.tangent.w) || std::abs(vertex.tangent.w) != 1.0F ||
            !(std::abs(glm::length(tangent) - 1.0F) < 1.0e-3F) ||
            !(std::abs(glm::dot(tangent, vertex.normal)) < 1.0e-3F)) {
            return false;
        }
    }
    return true;
}

} // namespace

int main() {
    SkinnedModel model;
    std::string error;
    const std::string path = std::string(TD_ASSET_DIR) + "/models/chiikawa.glb";
    if (!model.Load(path, error)) {
        std::cerr << error << '\n';
        return 1;
    }

    Expect(!model.Vertices().empty(), "model has vertices");
    Expect(!model.Indices().empty(), "model has indices");
    Expect(!model.Bones().empty(), "model has bones");
    Expect(!model.Images().empty(), "first enemy has an embedded face texture");
    Expect(HasValidTangentFrames(model), "first enemy tangents are unit length and orthogonal");
    Expect(model.Bones().size() <= static_cast<std::size_t>(SkinnedModel::kMaxBones),
           "bone count fits the shader limit");

    const int idle = model.FindClip("Idle");
    const int walk = model.FindClip("Walk");
    const int attack = model.FindClip("Attack");
    Expect(idle >= 0, "Idle clip exists");
    Expect(walk >= 0, "Walk clip exists");
    Expect(attack >= 0, "Attack clip exists");

    std::vector<glm::mat4> joints;
    for (const int clip : {idle, walk, attack}) {
        if (clip < 0) {
            continue;
        }
        model.ComputeJointMatrices(clip, 0.37F, joints);
        Expect(joints.size() == model.Bones().size(), "one joint matrix per bone");
        for (const glm::mat4& matrix : joints) {
            Expect(MatrixFinite(matrix), "joint matrix is finite");
        }
    }

    model.ComputeJointMatrices(-1, 0.0F, joints);
    for (const glm::mat4& matrix : joints) {
        Expect(MatrixFinite(matrix), "bind pose matrix is finite");
    }

    if (walk >= 0) {
        std::vector<glm::mat4> atStart;
        std::vector<glm::mat4> atQuarter;
        model.ComputeJointMatrices(walk, 0.0F, atStart);
        model.ComputeJointMatrices(walk, 0.25F, atQuarter);
        bool changed = false;
        for (std::size_t i = 0; i < atStart.size() && i < atQuarter.size(); ++i) {
            for (int column = 0; column < 4; ++column) {
                for (int row = 0; row < 4; ++row) {
                    changed |= std::abs(atStart[i][column][row] -
                                        atQuarter[i][column][row]) > 1.0e-4F;
                }
            }
        }
        Expect(changed, "walk animation changes joint matrices over time");
    }

    SkinnedModel fur;
    std::string furError;
    const std::string furPath = std::string(TD_ASSET_DIR) + "/models/zhang_xiaozhen.glb";
    if (!fur.Load(furPath, furError)) {
        std::cerr << furError << '\n';
        ++g_failures;
    } else {
        Expect(!fur.Vertices().empty(), "second enemy model has vertices");
        Expect(!fur.Indices().empty(), "second enemy model has indices");
        Expect(!fur.Bones().empty(), "second enemy model has bones");
        Expect(HasValidTangentFrames(fur), "second enemy tangents are unit length and orthogonal");
        Expect(fur.FindClip("Idle") >= 0, "second enemy Idle clip exists");
        Expect(fur.FindClip("Walk") >= 0, "second enemy Walk clip exists");
        Expect(fur.FindClip("Attack") >= 0, "second enemy Attack clip exists");
        std::vector<glm::mat4> furJoints;
        for (const char* name : {"Idle", "Walk", "Attack"}) {
            const int clip = fur.FindClip(name);
            if (clip < 0) {
                continue;
            }
            fur.ComputeJointMatrices(clip, 0.37F, furJoints);
            Expect(furJoints.size() == fur.Bones().size(),
                   "second enemy joint matrix count matches bones");
            for (const glm::mat4& matrix : furJoints) {
                Expect(MatrixFinite(matrix), "second enemy joint matrix is finite");
            }
        }
    }

    std::size_t extraBones = 0;
    std::size_t extraClips = 0;
    std::size_t extraVertices = 0;
    for (const char* filename : {"pink_sheep.glb", "sheep.glb", "talulah.glb"}) {
        SkinnedModel extra;
        std::string extraError;
        const std::string extraPath = std::string(TD_ASSET_DIR) + "/models/" + filename;
        if (!extra.Load(extraPath, extraError)) {
            std::cerr << "FAIL: " << extraError << '\n';
            ++g_failures;
            continue;
        }
        extraVertices += extra.Vertices().size();
        extraBones += extra.Bones().size();
        extraClips += extra.Clips().size();
        Expect(!extra.Vertices().empty(), "extra skinned model has vertices");
        Expect(!extra.Indices().empty(), "extra skinned model has indices");
        Expect(!extra.Bones().empty(), "extra skinned model has bones");
        Expect(HasValidTangentFrames(extra), "extra skinned model tangents are valid");
        Expect(extra.FindClip("Idle") >= 0, "extra skinned model has Idle");
        Expect(extra.FindClip("Walk") >= 0, "extra skinned model has Walk");
        Expect(extra.FindClip("Attack") >= 0, "extra skinned model has Attack");
        std::vector<glm::mat4> extraJoints;
        for (const char* clipName : {"Idle", "Walk", "Attack"}) {
            const int clip = extra.FindClip(clipName);
            if (clip < 0) {
                continue;
            }
            extra.ComputeJointMatrices(clip, 0.37F, extraJoints);
            Expect(extraJoints.size() == extra.Bones().size(),
                   "extra joint matrix count matches bones");
            for (const glm::mat4& matrix : extraJoints) {
                Expect(MatrixFinite(matrix), "extra joint matrix is finite");
            }
        }
    }

    const char* staticAssets[] = {
        "tower_linear.glb",
        "tower_fan.glb",
        "tower_pusher.glb",
        "tower_puller.glb",
        "route_box.glb",
        "pillar.glb",
        "rubble.glb",
        "float_pad.glb",
        "mushroom_jelly.glb",
        "mushroom_glass.glb",
        "mushroom_cluster.glb",
    };
    std::size_t totalStaticVertices = 0;
    std::size_t totalStaticImages = 0;
    const std::filesystem::path modelDir = std::filesystem::path(TD_ASSET_DIR) / "models";
    for (const char* filename : staticAssets) {
        StaticModel staticModel;
        std::string staticError;
        const std::filesystem::path staticPath = modelDir / filename;
        if (!staticModel.Load(staticPath, staticError)) {
            std::cerr << "FAIL: " << staticError << '\n';
            ++g_failures;
            continue;
        }
        totalStaticVertices += staticModel.Vertices().size();
        totalStaticImages += staticModel.Images().size();
        Expect(staticModel.Vertices().size() >= 400U, "static model has upgraded hard-surface vertex detail (>= 400)");
        Expect(!staticModel.Indices().empty(), "static model has indices");
        Expect(staticModel.Parts().size() >= 3U, "static model has >= 3 PBR material parts");
        Expect(staticModel.Images().size() >= 9U, "static model has embedded PBR PNG textures");

        bool normalsOk = true;
        bool uvsOk = true;
        for (const auto& v : staticModel.Vertices()) {
            const float nLen = glm::length(v.normal);
            if (!std::isfinite(nLen) || std::abs(nLen - 1.0F) > 1.0e-3F) {
                normalsOk = false;
            }
            if (!std::isfinite(v.uv.x) || !std::isfinite(v.uv.y)) {
                uvsOk = false;
            }
        }
        Expect(normalsOk, "static model normals are finite unit vectors");
        Expect(uvsOk, "static model UVs are finite");
        Expect(HasValidTangentFrames(staticModel), "static model tangents are unit length, orthogonal, with |w| == 1");

        // Validate all embedded PBR images decode strictly to 256x256 and BaseColor alpha == 255.
        bool allPartsHavePbrTex = true;
        bool allTextures256 = true;
        bool allBaseAlphaOpaque = true;
        for (const auto& part : staticModel.Parts()) {
            const int bcIdx = part.textures[BaseColor].image;
            const int nmIdx = part.textures[NormalMap].image;
            const int mrIdx = part.textures[MetallicRoughness].image;
            if (bcIdx < 0 || nmIdx < 0 || mrIdx < 0) {
                allPartsHavePbrTex = false;
                continue;
            }
            for (const int imgIdx : {bcIdx, nmIdx, mrIdx, part.textures[Emissive].image}) {
                if (imgIdx < 0) {
                    continue;
                }
                if (static_cast<std::size_t>(imgIdx) >= staticModel.Images().size()) {
                    allTextures256 = false;
                    continue;
                }
                const auto decoded = DecodeMaterialImage(staticModel.Images()[static_cast<std::size_t>(imgIdx)], modelDir);
                if (!decoded || decoded.width != 256 || decoded.height != 256) {
                    allTextures256 = false;
                } else if (imgIdx == bcIdx) {
                    for (std::size_t px = 3; px < decoded.rgba.size(); px += 4U) {
                        if (decoded.rgba[px] != 255U) {
                            allBaseAlphaOpaque = false;
                            break;
                        }
                    }
                }
            }
        }
        Expect(allPartsHavePbrTex, "every static material part binds BaseColor, Normal, and MetallicRoughness textures");
        Expect(allTextures256, "all embedded static PBR textures are strictly 256x256");
        Expect(allBaseAlphaOpaque, "all static BaseColor textures have strictly opaque alpha (255)");

        const glm::vec3 bMin = staticModel.BoundsMin();
        const glm::vec3 bMax = staticModel.BoundsMax();
        Expect(std::abs(bMin.y) < 1.0e-3F, "static model bottom sits strictly at Y = 0 (|minY| < 1e-3)");
        Expect(bMax.y > 0.10F, "static model has positive height");
        if (std::strcmp(filename, "float_pad.glb") == 0) {
            Expect(std::abs(bMax.y - 0.13F) < 1.0e-3F, "float_pad top deck sits flush at Y = 0.13");
        }
        const float maxFootprint = (std::strcmp(filename, "mushroom_glass.glb") == 0) ? 1.05F : 0.65F;
        Expect(std::abs(bMin.x) <= maxFootprint && std::abs(bMax.x) <= maxFootprint &&
               std::abs(bMin.z) <= maxFootprint && std::abs(bMax.z) <= maxFootprint,
               "static model footprint fits within tile bounds");
    }

    const char* towerRigAssets[] = {
        "tower_vanguard_crystal_knight_pbr.glb",
        "tower_guard_susanoo_arm_pbr.glb",
        "tower_defender_shu_bean_pbr.glb",
        "tower_sniper_sami_longbow_pbr.glb",
        "tower_caster_mech_accord_pbr.glb",
        "tower_medic_bio_crystal_pbr.glb",
        "tower_supporter_prayer_bell_pbr.glb",
        "tower_specialist_folding_fan_pbr.glb",
    };
    static_assert(std::size(towerRigAssets) == 8U, "gallery expects eight tower rigs");
    std::size_t towerVertices = 0;
    std::size_t towerParts = 0;
    std::size_t towerClipChannels = 0;
    for (const char* filename : towerRigAssets) {
        StaticRig rig;
        std::string rigError;
        const std::filesystem::path rigPath = modelDir / filename;
        if (!rig.Load(rigPath, rigError)) {
            std::cerr << "FAIL: " << rigError << '\n';
            ++g_failures;
            continue;
        }
        towerVertices += rig.Geometry().Vertices().size();
        towerParts += rig.Geometry().Parts().size();
        Expect(!rig.Geometry().Vertices().empty() && !rig.Geometry().Indices().empty(),
               "tower rig has triangle geometry");
        Expect(rig.PartNodes().size() == rig.Geometry().Parts().size(),
               "tower rig maps every material part to an animated node");
        // 2A：新资产按职业拆分攻击轨道（Attack_Single / Attack_Push ...），
        // 不再保证存在通用的 "Attack"，这里按"任意一条攻击轨"验收。
        const bool hasAttackTrack =
            rig.FindAnimation("Attack") >= 0 ||
            rig.FindAnimation("Attack_Single") >= 0 ||
            rig.FindAnimation("Attack_Triple") >= 0 ||
            rig.FindAnimation("Attack_Charged") >= 0 ||
            rig.FindAnimation("Attack_Push") >= 0 ||
            rig.FindAnimation("Attack_Pull") >= 0;
        Expect(rig.FindAnimation("Idle") >= 0 && hasAttackTrack,
               "tower rig has Idle and attack node animations");
        Expect(std::abs(rig.BoundsMin().y) < 1.0e-3F && rig.Height() > 0.5F,
               "tower rig rests on Y = 0 with positive height");
        std::vector<glm::mat4> rest;
        std::vector<glm::mat4> posed;
        rig.RestWorld(rest);
        const int idleClip = rig.FindAnimation("Idle");
        rig.SampleWorld(idleClip, 0.37F, posed);
        Expect(rest.size() == posed.size() && !rest.empty(),
               "tower rig samples one world matrix per node");
        bool partNodesValid = true;
        for (const int node : rig.PartNodes()) {
            partNodesValid = partNodesValid && node >= 0 && node < static_cast<int>(rest.size());
        }
        Expect(partNodesValid, "every tower rig material part references a valid node");
        bool matricesFinite = true;
        bool animationMoves = false;
        for (std::size_t i = 0; i < posed.size(); ++i) {
            matricesFinite = matricesFinite && MatrixFinite(posed[i]);
            for (int c = 0; c < 4; ++c) {
                for (int r = 0; r < 4; ++r) {
                    animationMoves |= std::abs(rest[i][c][r] - posed[i][c][r]) > 1.0e-5F;
                }
            }
        }
        Expect(matricesFinite, "tower rig animated node matrices are finite");
        Expect(animationMoves, "tower rig Idle animation actually moves a node");
        if (idleClip >= 0) {
            for (const auto& channel : rig.Animations()[static_cast<std::size_t>(idleClip)].channels) {
                towerClipChannels += channel.keys.size();
            }
        }
    }
    Expect(towerVertices > 1000U && towerParts >= 50U && towerClipChannels > 100U,
           "eight tower rigs provide substantial geometry, PBR parts, and animation keys");

    const char* smallPartAssets[] = {
        "drone_carlton_pbr.glb",
        "proj_sniper_arrow_single.glb",
        "proj_sniper_arrow_triple.glb",
        "proj_sniper_arrow_charged.glb",
    };
    for (const char* filename : smallPartAssets) {
        StaticRig part;
        std::string partError;
        if (!part.Load(modelDir / filename, partError)) {
            std::cerr << "FAIL: " << partError << '\n';
            ++g_failures;
            continue;
        }
        Expect(!part.Geometry().Vertices().empty() && !part.Geometry().Parts().empty(),
               "gallery small part has geometry and materials");
    }

    if (g_failures == 0) {
        std::cout << "model_test: OK (first " << model.Vertices().size()
                  << " vertices, second " << fur.Vertices().size()
                  << " vertices, extra " << extraVertices
                  << " vertices, 11 static models " << totalStaticVertices
                  << " vertices / " << totalStaticImages << " 256x256 PBR PNGs, "
                  << model.Bones().size() << " + " << fur.Bones().size() << " + "
                  << extraBones << " bones, "
                  << model.Clips().size() << " + " << fur.Clips().size() << " + "
                  << extraClips << " clips)\n";
        return 0;
    }

    std::cerr << "model_test: " << g_failures << " failure(s)\n";
    return 1;
}
