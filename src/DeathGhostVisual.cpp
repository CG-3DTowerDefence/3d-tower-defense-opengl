#include "DeathGhostVisual.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "Camera.h"
#include "Deployment.h"
#include "Game.h"
#include "GpuTimer.h"
#include "HudLayout.h"
#include "SceneRenderer.h"

#include <GLFW/glfw3.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

constexpr float kStep = 1.0F / 60.0F;

void Require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int ParseStyle(std::string_view style) {
    if (style == "normal") return 0;
    if (style == "frozen") return 1;
    if (style == "void") return 2;
    if (style == "pillar") return 3;
    throw std::invalid_argument("Death ghost style must be normal, frozen, void or pillar.");
}

const char* StyleName(int style) {
    constexpr const char* names[] = {"normal", "frozen", "void", "pillar"};
    return names[static_cast<std::size_t>(style)];
}

std::optional<td::CombatVisualEvent> FindDeathEvent(const Game& game, int style, std::uint32_t enemyId = 0) {
    const float now = game.GetEnvironment().AnimationTime();
    for (const auto& event : game.GetCombatVisualEvents()) {
        if (event.kind != td::CombatVfxKind::EnemyDeath || event.slotIndex != style ||
            (enemyId != 0 && event.sourceId != enemyId)) continue;
        const float age = now - event.spawnSimTime;
        if (age >= 0.0F && age <= event.durationSec) return event;
    }
    return std::nullopt;
}

class VisualScene {
public:
    VisualScene(GLFWwindow* window, const std::filesystem::path& shaders, const std::filesystem::path& hdr)
        : m_window(window), game(Game::kMaxCost), renderer(shaders, hdr, game.Grid()) {
        glfwGetWindowSize(window, &m_windowSize.x, &m_windowSize.y);
        glfwGetFramebufferSize(window, &m_framebufferSize.x, &m_framebufferSize.y);
        Require(m_windowSize.x > 0 && m_windowSize.y > 0 &&
                m_framebufferSize.x > 0 && m_framebufferSize.y > 0,
                "Death ghost capture requires a non-zero native framebuffer.");
        camera.SetViewport(m_framebufferSize.x, m_framebufferSize.y);
        hud = MakeHudLayout(m_windowSize.x, m_windowSize.y);
        ApplyQualityPreset(settings, QualityPreset::HighPerformance);
        settings.autoRenderScale = false;
        settings.renderScale = 1.0F;
        game.ForceEnvironment(EnvironmentState::Normal);
        glfwSwapInterval(0);
    }

    void AimAt(const glm::vec3& position) {
        const glm::vec3 target = position + glm::vec3{0.0F, 0.48F, 0.0F};
        camera.SetCinematicPose(target + glm::vec3{2.9F, 2.2F, 3.4F}, target, 0.0F);
    }

    void Render(float deltaSeconds) {
        glfwPollEvents();
        Require(glfwWindowShouldClose(m_window) == GLFW_FALSE, "Death ghost capture window closed unexpectedly.");
        timer.Poll();
        renderer.Draw(game, camera, deployment, std::nullopt, hud, {-1.0F, -1.0F},
                      m_windowSize.x, m_windowSize.y, m_framebufferSize, false, BeatFrame{}, settings,
                      false, deltaSeconds, timer, true);
        timer.End();
    }

    void Present() {
        glfwSwapBuffers(m_window);
    }

    void Advance(float deltaSeconds = kStep) {
        game.Update(deltaSeconds);
        Render(deltaSeconds);
        Present();
    }

    std::vector<std::uint8_t> ReadPixels() const {
        glFinish();
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        glReadBuffer(GL_BACK);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        const auto count = static_cast<std::size_t>(m_framebufferSize.x) *
                           static_cast<std::size_t>(m_framebufferSize.y) * 4U;
        std::vector<std::uint8_t> pixels(count);
        glReadPixels(0, 0, m_framebufferSize.x, m_framebufferSize.y, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        return pixels;
    }

    glm::ivec2 FramebufferSize() const { return m_framebufferSize; }

    GLFWwindow* m_window;
    Game game;
    Deployment deployment;
    Camera camera;
    HudLayout hud{};
    RenderSettings settings;
    SceneRenderer renderer;
    GpuTimer timer;
    glm::ivec2 m_windowSize{};
    glm::ivec2 m_framebufferSize{};
};

void WritePng(const std::filesystem::path& path, const std::vector<std::uint8_t>& pixels, glm::ivec2 size) {
    stbi_flip_vertically_on_write(1);
    const int result = stbi_write_png(path.string().c_str(), size.x, size.y, 4, pixels.data(), size.x * 4);
    Require(result != 0, "Could not write death ghost PNG.");
}

void Capture(VisualScene& scene, const std::filesystem::path& output, const std::string& phase) {
    const auto pixels = scene.ReadPixels();
    WritePng(output / (phase + ".png"), pixels, scene.FramebufferSize());
    scene.Present();
}

void AdvanceTo(VisualScene& scene, float targetTime) {
    int guard = 0;
    while (scene.game.GetEnvironment().AnimationTime() < targetTime) {
        Require(++guard <= 120, "Death ghost capture timeline did not converge.");
        scene.Advance();
    }
}

td::CombatVisualEvent PrepareDirectDeath(VisualScene& scene, int style) {
    scene.game.StartWave();
    for (int frame = 0; frame < 900 && scene.game.Enemies().empty(); ++frame) scene.Advance();
    Require(!scene.game.Enemies().empty(), "No enemy spawned for death ghost capture.");
    for (int frame = 0; frame < 20; ++frame) scene.Advance();

    const std::uint32_t enemyId = scene.game.Enemies().front().id;
    scene.AimAt(scene.game.Enemies().front().position);
    for (int frame = 0; frame < 4; ++frame) scene.Advance();
    if (style == 1) {
        Require(scene.game.SetEnemyFrozen(enemyId, 4.0F), "Could not freeze the capture enemy.");
        scene.Advance();
    }

    Game::DamageEvent damage{};
    damage.rawAmount = 1.0e9F;
    damage.type = DamageType::True;
    damage.cause = style == 2 ? Game::DamageCause::VoidKill : Game::DamageCause::DirectAttack;
    damage.countsAsHit = style != 2;
    damage.damageOriginPos = scene.game.Enemies().front().position + glm::vec3{-2.0F, 0.0F, 0.0F};
    Require(scene.game.ApplyDamage(enemyId, damage), "Could not kill the capture enemy.");
    scene.game.Update(kStep);
    const auto event = FindDeathEvent(scene.game, style, enemyId);
    Require(event.has_value(), "The expected EnemyDeath event was not emitted.");
    scene.Render(kStep);
    return *event;
}

td::CombatVisualEvent PreparePillarDeath(VisualScene& scene) {
    Require(scene.game.PlaceTower({kPillarAttackCell, TowerPreset::Line, Facing::North}) == Game::Placement::Allowed,
            "Could not place the pillar capture tower.");
    scene.AimAt(scene.game.Grid().CellCenter({7, 3}));
    scene.game.StartWave();
    for (int frame = 0; frame < 1200; ++frame) {
        scene.game.Update(kStep);
        const auto event = FindDeathEvent(scene.game, 3);
        scene.Render(kStep);
        if (event) return *event;
        scene.Present();
    }
    throw std::runtime_error("The real pillar collapse did not crush an enemy within 20 seconds.");
}

void CloseWithWindowMessage(VisualScene& scene) {
    const HWND hwnd = FindWindowW(L"GLFW30", nullptr);
    Require(hwnd != nullptr, "Could not find the capture window for WM_CLOSE.");
    Require(PostMessageW(hwnd, WM_CLOSE, 0, 0) != 0, "Could not post WM_CLOSE to the capture window.");
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{3};
    while (glfwWindowShouldClose(scene.m_window) == GLFW_FALSE && std::chrono::steady_clock::now() < deadline) {
        glfwWaitEventsTimeout(0.05);
    }
    Require(glfwWindowShouldClose(scene.m_window) == GLFW_TRUE, "WM_CLOSE did not close the capture window.");
}

} // namespace

void RunDeathGhostVisual(GLFWwindow* window, const std::filesystem::path& shaders,
                         const std::filesystem::path& hdr, std::string_view styleName,
                         const std::filesystem::path& outputDirectory) {
    const int style = ParseStyle(styleName);
    std::filesystem::create_directories(outputDirectory);
    VisualScene scene(window, shaders, hdr);
    const auto death = style == 3 ? PreparePillarDeath(scene) : PrepareDirectDeath(scene, style);
    Require(scene.renderer.ActiveDeathGhostCount() > 0, "EnemyDeath did not capture a DeathGhost from history.");

    const std::string prefix = StyleName(style);
    Capture(scene, outputDirectory, prefix + "_00_impact");
    AdvanceTo(scene, death.spawnSimTime + 0.1667F);
    Capture(scene, outputDirectory, prefix + "_01_collapse");
    AdvanceTo(scene, death.spawnSimTime + 0.3800F);
    Require(scene.renderer.ActiveDeathGhostCount() > 0, "DeathGhost expired before the dissolve capture.");
    Capture(scene, outputDirectory, prefix + "_02_dissolve");

    const auto activeAtPause = scene.renderer.ActiveDeathGhostCount();
    scene.game.TogglePause();
    Require(scene.game.IsPaused(), "Could not pause the death ghost scene.");
    scene.Render(0.0F);
    scene.Present();
    scene.Render(0.0F);
    const auto pausedA = scene.ReadPixels();
    WritePng(outputDirectory / (prefix + "_03_pause_a.png"), pausedA, scene.FramebufferSize());
    scene.Present();
    scene.Render(0.0F);
    const auto pausedB = scene.ReadPixels();
    WritePng(outputDirectory / (prefix + "_04_pause_b.png"), pausedB, scene.FramebufferSize());
    scene.Present();

    Require(pausedA.size() == pausedB.size() && !pausedA.empty(), "Pause capture sizes do not match.");
    int maxByteDifference = 0;
    std::uint64_t differenceSum = 0;
    std::vector<std::uint8_t> difference(pausedA.size());
    for (std::size_t i = 0; i < pausedA.size(); ++i) {
        const int delta = std::abs(static_cast<int>(pausedA[i]) - static_cast<int>(pausedB[i]));
        maxByteDifference = std::max(maxByteDifference, delta);
        differenceSum += static_cast<std::uint64_t>(delta);
        difference[i] = static_cast<std::uint8_t>(delta);
    }
    const double maxDifference = static_cast<double>(maxByteDifference) / 255.0;
    const double meanDifference = static_cast<double>(differenceSum) /
                                  (static_cast<double>(pausedA.size()) * 255.0);
    WritePng(outputDirectory / (prefix + "_05_pause_diff.png"), difference, scene.FramebufferSize());

    std::ofstream report(outputDirectory / (prefix + "_report.txt"));
    Require(report.good(), "Could not open the death ghost report.");
    report << std::setprecision(12)
           << "style=" << prefix << '\n'
           << "enemyId=" << death.sourceId << '\n'
           << "activeGhostsAtPause=" << activeAtPause << '\n'
           << "width=" << scene.FramebufferSize().x << '\n'
           << "height=" << scene.FramebufferSize().y << '\n'
           << "MAX=" << maxDifference << '\n'
           << "MEAN=" << meanDifference << '\n';
    report.close();
    std::cout << "DEATH_GHOST_STYLE=" << prefix
              << " ACTIVE=" << activeAtPause
              << " PAUSE_MAX=" << maxDifference
              << " PAUSE_MEAN=" << meanDifference << '\n';
    Require(maxByteDifference == 0 && meanDifference == 0.0,
            "Paused death ghost frames are not pixel-identical.");
    CloseWithWindowMessage(scene);
}
