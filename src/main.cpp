#include "Camera.h"
#include "GameUi.h"
#include "MapGrid.h"
#include "Mesh.h"
#include "Picking.h"
#include "Primitives.h"
#include "Shader.h"
#include "TowerRenderer.h"
#include "TowerSystem.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <exception>
#include <filesystem>
#include <iostream>
#include <optional>
#include <stdexcept>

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

const glm::vec3 kValidHighlightColor{0.25F, 1.0F, 0.40F};
const glm::vec3 kInvalidHighlightColor{1.0F, 0.30F, 0.25F};
const glm::vec3 kNoTint{1.0F, 1.0F, 1.0F};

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
    bool imguiContextCreated = false;
    bool imguiGlfwInitialized = false;
    bool imguiOpenGlInitialized = false;

    try {
        const MapGrid mapGrid(kMapCellsX, kMapCellsZ, kTileSize);

        Camera camera;
        camera.SetBounds(mapGrid.Min(), mapGrid.Max());

        TowerSystem towerSystem(mapGrid);

        Shader shader(shaderDir / "mesh.vert", shaderDir / "mesh.frag");
        Mesh gridMesh =
            CreateGridMesh(mapGrid.CellsX(), mapGrid.CellsZ(), mapGrid.TileSize());
        Mesh highlightMesh = CreateCellHighlightMesh(mapGrid.TileSize());
        TowerRenderer towerRenderer;

        glEnable(GL_DEPTH_TEST);
        glClearColor(0.12F, 0.18F, 0.24F, 1.0F);

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        imguiContextCreated = true;
        GameUi::LoadChineseFont();
        GameUi::ApplyStyle();

        if (!ImGui_ImplGlfw_InitForOpenGL(window, true)) {
            throw std::runtime_error("ImGui GLFW 后端初始化失败。");
        }
        imguiGlfwInitialized = true;

        if (!ImGui_ImplOpenGL3_Init("#version 450")) {
            throw std::runtime_error("ImGui OpenGL3 后端初始化失败。");
        }
        imguiOpenGlInitialized = true;

        double previousTime = glfwGetTime();
        bool previousRightDown = false;
        bool previousEscapeDown = false;
        std::optional<TowerType> draggingType;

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

            // 底部 HUD 占一行，场景视口只使用上方区域。
            const float scaleY =
                windowHeight > 0
                    ? static_cast<float>(framebufferHeight) /
                          static_cast<float>(windowHeight)
                    : 1.0F;
            const float barHeightLogical =
                std::min(kBottomBarHeight, static_cast<float>(windowHeight));
            const int barHeightPixels = std::clamp(
                static_cast<int>(barHeightLogical * scaleY), 0, framebufferHeight);
            const int sceneFbHeight =
                std::max(framebufferHeight - barHeightPixels, 1);
            const int sceneLogicalHeight =
                std::max(1, windowHeight - static_cast<int>(barHeightLogical));

            camera.SetViewport(std::max(framebufferWidth, 1), sceneFbHeight);
            towerSystem.Update(deltaSeconds);

            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();

            const UiOutput ui = GameUi::Draw(towerSystem, draggingType);

            // 放置流程不移动相机，始终使用全景视角。
            if (ui.pressedCard.has_value()) {
                draggingType = ui.pressedCard;
            }

            double cursorX = 0.0;
            double cursorY = 0.0;
            glfwGetCursorPos(window, &cursorX, &cursorY);

            const bool cursorInScene =
                windowWidth > 0 && windowHeight > 0 &&
                cursorX >= 0.0 && cursorX < static_cast<double>(windowWidth) &&
                cursorY >= 0.0 &&
                cursorY < static_cast<double>(sceneLogicalHeight);

            std::optional<TileCoord> hoveredCell;
            if (cursorInScene) {
                const Ray ray = BuildRayFromScreen(
                    camera, static_cast<float>(cursorX),
                    static_cast<float>(cursorY), windowWidth, sceneLogicalHeight);
                const std::optional<glm::vec3> groundHit =
                    IntersectGroundPlane(ray, 0.0F);
                if (groundHit.has_value()) {
                    hoveredCell = mapGrid.WorldToCell(*groundHit);
                }
            }

            const bool rightDown =
                glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
            const bool escapeDown =
                glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS;

            if ((rightDown && !previousRightDown) ||
                (escapeDown && !previousEscapeDown)) {
                draggingType.reset();
            }
            previousRightDown = rightDown;
            previousEscapeDown = escapeDown;

            const bool leftDown =
                glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;

            // 松开左键时结算一次拖动：合法格放置，其余情况取消。
            if (draggingType.has_value() && !leftDown) {
                if (hoveredCell.has_value() &&
                    towerSystem.CheckPlacement(*draggingType, *hoveredCell) ==
                        PlaceError::None) {
                    towerSystem.Place(*draggingType, *hoveredCell);
                }
                draggingType.reset();
            }

            const glm::mat4 viewProjection =
                camera.Projection() * camera.View();

            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

            glViewport(0, barHeightPixels, std::max(framebufferWidth, 1),
                       sceneFbHeight);
            glEnable(GL_DEPTH_TEST);
            glDisable(GL_BLEND);

            shader.Use();
            shader.SetMat4("uViewProjection", viewProjection);
            shader.SetVec3("uTint", kNoTint);
            shader.SetFloat("uAlpha", 1.0F);

            shader.SetMat4("uModel", glm::mat4(1.0F));
            gridMesh.Draw();

            towerRenderer.Draw(towerSystem, mapGrid, shader);

            if (draggingType.has_value() && hoveredCell.has_value()) {
                const bool valid =
                    towerSystem.CheckPlacement(*draggingType, *hoveredCell) ==
                    PlaceError::None;

                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

                shader.SetVec3("uTint", valid ? kValidHighlightColor
                                              : kInvalidHighlightColor);
                shader.SetFloat("uAlpha", 0.35F);
                shader.SetMat4(
                    "uModel",
                    glm::translate(
                        glm::mat4(1.0F),
                        mapGrid.CellCenter(*hoveredCell) +
                            glm::vec3(0.0F, 0.02F, 0.0F)));
                highlightMesh.Draw();

                towerRenderer.DrawGhost(towerSystem.Definition(*draggingType),
                                        mapGrid.CellCenter(*hoveredCell), valid,
                                        shader);

                glDisable(GL_BLEND);
            }

            glViewport(0, 0, std::max(framebufferWidth, 1),
                       std::max(framebufferHeight, 1));
            ImGui::Render();
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

            glfwSwapBuffers(window);
        }

        if (imguiOpenGlInitialized) {
            ImGui_ImplOpenGL3_Shutdown();
        }
        if (imguiGlfwInitialized) {
            ImGui_ImplGlfw_Shutdown();
        }
        if (imguiContextCreated) {
            ImGui::DestroyContext();
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        if (imguiOpenGlInitialized) {
            ImGui_ImplOpenGL3_Shutdown();
        }
        if (imguiGlfwInitialized) {
            ImGui_ImplGlfw_Shutdown();
        }
        if (imguiContextCreated) {
            ImGui::DestroyContext();
        }
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }

    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
