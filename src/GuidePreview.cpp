#include "GuidePreview.h"
#include "SceneRenderer.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace {
struct PreviewState {
    GLint framebuffer{}, program{}, vao{}, depthFunc{}, viewport[4]{};
    GLint maps[MaterialChannels]{};
    GLboolean mask{};
    static constexpr GLenum caps[] = {GL_DEPTH_TEST, GL_BLEND, GL_CULL_FACE, GL_SCISSOR_TEST, GL_FRAMEBUFFER_SRGB};
    GLboolean enabled[std::size(caps)]{};

    PreviewState() {
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
        glGetIntegerv(GL_VIEWPORT, viewport);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &mask);
        glGetIntegerv(GL_DEPTH_FUNC, &depthFunc);
        for (GLuint i = 0; i < MaterialChannels; ++i)
            glGetIntegeri_v(GL_TEXTURE_BINDING_2D, 7 + i, &maps[i]);
        for (size_t i = 0; i < std::size(caps); ++i) {
            enabled[i] = glIsEnabled(caps[i]);
            if (caps[i] == GL_DEPTH_TEST) glEnable(caps[i]);
            else glDisable(caps[i]);
        }
        glDepthFunc(GL_LESS);
        glDepthMask(GL_TRUE);
    }
    ~PreviewState() {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
        glUseProgram(program);
        glBindVertexArray(vao);
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        glDepthMask(mask);
        glDepthFunc(depthFunc);
        GLint active{};
        glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
        for (GLuint i = 0; i < MaterialChannels; ++i) {
            glActiveTexture(GL_TEXTURE0 + 7 + i);
            glBindTexture(GL_TEXTURE_2D, maps[i]);
        }
        glActiveTexture(active);
        for (size_t i = 0; i < std::size(caps); ++i) {
            if (enabled[i]) glEnable(caps[i]);
            else glDisable(caps[i]);
        }
    }
};
}

GuidePreview::GuidePreview(const std::filesystem::path& dir)
    : shader(dir / "guide.vert", dir / "guide.frag") {}

GLuint GuidePreview::Draw(const SceneRenderer& scene, int selection, float time, float yaw, float zoom) {
    const auto* tower = selection >= 0 ? scene.Gallery().FindClassItem(static_cast<td::TowerClass>(selection)) : nullptr;
    const auto enemy = scene.GuideModel(selection);
    if (!tower && !(enemy.mesh && enemy.model)) return 0;
    PreviewState restore;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target.Id());
    glViewport(0, 0, size, size);
    const GLfloat clear[4]{};
    const GLfloat farZ = 1;
    glClearBufferfv(GL_COLOR, 0, clear);
    glClearBufferfv(GL_DEPTH, 0, &farZ);
    shader.Use();
    const auto lo = tower ? tower->rig.BoundsMin() : enemy.mesh->BoundsMin();
    const auto hi = tower ? tower->rig.BoundsMax() : enemy.mesh->BoundsMax();
    const auto extent = hi - lo;
    const float radius = 0.60F * std::max({extent.x, extent.y, extent.z, 0.1F});
    const auto view = glm::lookAt(glm::vec3{0, 0.8F, 3} * radius, glm::vec3{0}, glm::vec3{0,1,0});
    const float span = radius / zoom;
    shader.SetMat4("uViewProjection", glm::ortho(-span,span,-span,span,0.01F,6*radius) * view);
    const float angle = (tower ? 3.78F : -0.22F) + yaw;
    const auto base = glm::translate(glm::rotate(glm::mat4{1}, angle, {0,1,0}), -0.5F * (lo + hi));
    shader.SetInt("uSkinned", tower ? 0 : 1);
    const auto& materials = scene.Pbr().Materials();
    if (tower) {
        matrices.resize(tower->restWorld.size());
        poses.resize(matrices.size());
        tower->rig.SampleWorld(tower->idleClip, time, true, matrices.data(), poses);
        for (int i = 0; i < tower->mesh->PartCount(); ++i) {
            const int node = tower->rig.PartNodes()[static_cast<size_t>(i)];
            shader.SetMat4("uModel", node < 0 ? base : base * matrices[static_cast<size_t>(node)]);
            tower->mesh->DrawSubPart(i, shader, materials, true);
        }
    } else {
        const int clip = enemy.idle;
        const float duration = clip < 0 ? 0.0F : enemy.model->Clips()[static_cast<size_t>(clip)].duration;
        enemy.model->ComputeJointMatrices(clip, duration > 0 ? std::fmod(time, duration) : 0, matrices);
        shader.SetMat4("uModel", base);
        shader.SetMat4Array("uJoints", matrices.data(), static_cast<int>(matrices.size()));
        enemy.mesh->DrawMaterials(shader, materials, true);
    }
    return color.Id();
}
