#pragma once
#include "RenderTargets.h"
#include "Shader.h"
#include "StaticRig.h"

class SceneRenderer;

// A fixed-size, fully redrawn menu surface. Meshes and textures stay owned by the scene.
class GuidePreview {
public:
    explicit GuidePreview(const std::filesystem::path& dir);
    GLuint Draw(const SceneRenderer& scene, int selection, float time, float yaw, float zoom);

private:
    static constexpr int size = 768;
    Shader shader;
    Texture2D color{size, size, GL_RGBA8, GL_LINEAR};
    Texture2D depth{size, size, GL_DEPTH_COMPONENT32F, GL_NEAREST};
    Framebuffer target{color, &depth};
    std::vector<glm::mat4> matrices;
    std::vector<StaticRig::NodePose> poses;
};
