#include "SkinnedModel.h"

#include <glm/glm.hpp>

#include <cmath>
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

bool HasValidTangentFrames(const SkinnedModel& model) {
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
    const std::string path = std::string(TD_ASSET_DIR) + "/models/monster.glb";
    if (!model.Load(path, error)) {
        std::cerr << error << '\n';
        return 1;
    }

    Expect(!model.Vertices().empty(), "model has vertices");
    Expect(!model.Indices().empty(), "model has indices");
    Expect(!model.Bones().empty(), "model has bones");
    Expect(HasValidTangentFrames(model), "red monster tangents are unit length and orthogonal");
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
    const std::string furPath = std::string(TD_ASSET_DIR) + "/models/furmonster.glb";
    if (!fur.Load(furPath, furError)) {
        std::cerr << furError << '\n';
        ++g_failures;
    } else {
        Expect(!fur.Vertices().empty(), "fur model has vertices");
        Expect(!fur.Indices().empty(), "fur model has indices");
        Expect(!fur.Bones().empty(), "fur model has bones");
        Expect(HasValidTangentFrames(fur), "fur monster tangents are unit length and orthogonal");
        Expect(fur.FindClip("Idle") >= 0, "fur Idle clip exists");
        Expect(fur.FindClip("Walk") >= 0, "fur Walk clip exists");
        Expect(fur.FindClip("Attack") >= 0, "fur Attack clip exists");
        std::vector<glm::mat4> furJoints;
        for (const char* name : {"Idle", "Walk", "Attack"}) {
            const int clip = fur.FindClip(name);
            if (clip < 0) {
                continue;
            }
            fur.ComputeJointMatrices(clip, 0.37F, furJoints);
            Expect(furJoints.size() == fur.Bones().size(),
                   "fur joint matrix count matches bones");
            for (const glm::mat4& matrix : furJoints) {
                Expect(MatrixFinite(matrix), "fur joint matrix is finite");
            }
        }
    }

    if (g_failures == 0) {
        std::cout << "model_test: OK (red " << model.Vertices().size()
                  << " vertices, fur " << fur.Vertices().size()
                  << " vertices, " << model.Bones().size() << " + "
                  << fur.Bones().size() << " bones, "
                  << model.Clips().size() << " + " << fur.Clips().size()
                  << " clips)\n";
        return 0;
    }

    std::cerr << "model_test: " << g_failures << " failure(s)\n";
    return 1;
}
