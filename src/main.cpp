#include "Camera.h"
#include "MapGrid.h"
#include "Mesh.h"
#include "Picking.h"
#include "Primitives.h"
#include "Shader.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <exception>
#include <filesystem>
#include <iostream>
#include <optional>

#ifndef TD_SHADER_DIR
#error "TD_SHADER_DIR 未定义；请通过 CMake 配置构建项目。"
#endif

namespace {

constexpr int kWindowWidth = 1280;
constexpr int kWindowHeight = 720;

// 切片约定：地图以原点为中心，1 格 = 1 世界单位。
// 当前地图是 16 列 × 8 行（横向 16、纵深 8）；接入关卡数据后这些常量会被替换。
constexpr int kMapCellsX = 16;
constexpr int kMapCellsZ = 8;
constexpr float kTileSize = 1.0F;

void onFramebufferResized(GLFWwindow*, int width, int height) {
    glViewport(0, 0, width, height);
}

} // namespace

int main() {
    if (glfwInit() != GLFW_TRUE) {
        std::cerr << "GLFW 初始化失败。\n";
        return 1;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow* window =
        glfwCreateWindow(kWindowWidth, kWindowHeight, "3D Tower Defense", nullptr, nullptr);
    if (window == nullptr) {
        std::cerr << "创建 OpenGL 4.5 Core 窗口失败。\n";
        glfwTerminate();
        return 1;
    }

    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    if (gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) == 0) {
        std::cerr << "GLAD 加载 OpenGL 函数失败。\n";
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }

    glfwSetFramebufferSizeCallback(window, onFramebufferResized);
    int framebufferWidth = 0;
    int framebufferHeight = 0;
    glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);
    onFramebufferResized(window, framebufferWidth, framebufferHeight);

    std::cout << "OpenGL: " << glGetString(GL_VERSION) << '\n';
    std::cout << "显卡: " << glGetString(GL_RENDERER) << '\n';

    const std::filesystem::path shaderDir = std::filesystem::u8path(TD_SHADER_DIR);

    try {
        const MapGrid mapGrid(kMapCellsX, kMapCellsZ, kTileSize);

        Camera camera;
        camera.SetBounds(mapGrid.Min(), mapGrid.Max());

        Shader shader(shaderDir / "mesh.vert", shaderDir / "mesh.frag");
        Mesh gridMesh =
            CreateGridMesh(mapGrid.CellsX(), mapGrid.CellsZ(), mapGrid.TileSize());
        Mesh cubeMesh = CreateCubeMesh(1.0F);
        Mesh highlightMesh = CreateCellHighlightMesh(mapGrid.TileSize());

        glEnable(GL_DEPTH_TEST);
        glClearColor(0.12F, 0.18F, 0.24F, 1.0F);

        double previousTime = glfwGetTime();
        bool previousLeftDown = false;
        bool previousRightDown = false;
        bool previousEscapeDown = false;

        while (glfwWindowShouldClose(window) == GLFW_FALSE) {
            glfwPollEvents();

            const double now = glfwGetTime();
            const float deltaSeconds =
                std::min(static_cast<float>(now - previousTime), 0.1F);
            previousTime = now;

            int windowWidth = 0;
            int windowHeight = 0;
            glfwGetWindowSize(window, &windowWidth, &windowHeight);
            glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);

            camera.SetViewport(framebufferWidth, framebufferHeight);
            camera.Update(deltaSeconds);

            // 拾取始终使用当前帧的相机矩阵，因此推近过程中高亮不会滞后。
            double cursorX = 0.0;
            double cursorY = 0.0;
            glfwGetCursorPos(window, &cursorX, &cursorY);
            const Ray ray = BuildRayFromScreen(
                camera, static_cast<float>(cursorX), static_cast<float>(cursorY),
                windowWidth, windowHeight, framebufferWidth, framebufferHeight);
            const std::optional<glm::vec3> groundHit =
                IntersectGroundPlane(ray, 0.0F);

            std::optional<TileCoord> hoveredCell;
            if (groundHit) {
                hoveredCell = mapGrid.WorldToCell(*groundHit);
            }

            const bool leftDown =
                glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
            const bool rightDown =
                glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
            const bool escapeDown =
                glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS;

            if (leftDown && !previousLeftDown) {
                if (camera.GetMode() == Camera::Mode::Overview && hoveredCell) {
                    // 方案 A：一次操作聚焦一个格子，完成后自动退回全景。
                    camera.FocusOn(mapGrid.CellCenter(*hoveredCell));
                } else if (camera.GetMode() == Camera::Mode::Focused) {
                    camera.ReturnToOverview();
                }
            }
            if ((rightDown && !previousRightDown) ||
                (escapeDown && !previousEscapeDown)) {
                camera.ReturnToOverview();
            }

            previousLeftDown = leftDown;
            previousRightDown = rightDown;
            previousEscapeDown = escapeDown;

            const glm::mat4 viewProjection = camera.Projection() * camera.View();

            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

            shader.Use();
            shader.SetMat4("uViewProjection", viewProjection);
            shader.SetFloat("uAlpha", 1.0F);

            shader.SetMat4("uModel", glm::mat4(1.0F));
            gridMesh.Draw();

            // 立方体半边长 1，向上平移 1 后正好坐在地面上。
            shader.SetMat4(
                "uModel",
                glm::translate(glm::mat4(1.0F), glm::vec3(0.0F, 1.0F, 0.0F)));
            cubeMesh.Draw();

            if (hoveredCell) {
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                shader.SetFloat("uAlpha", 0.35F);
                const glm::vec3 highlightPosition =
                    mapGrid.CellCenter(*hoveredCell) +
                    glm::vec3(0.0F, 0.02F, 0.0F);
                shader.SetMat4(
                    "uModel",
                    glm::translate(glm::mat4(1.0F), highlightPosition));
                highlightMesh.Draw();
                glDisable(GL_BLEND);
            }

            glfwSwapBuffers(window);
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }

    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
