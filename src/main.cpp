#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#ifdef _WIN32
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 0x00000001;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

#include "Camera.h"
#include "Deployment.h"
#include "Game.h"
#include "PartyMode.h"
#include "Picking.h"
#include "RenderDebugPanel.h"
#include "RenderingBenchmark.h"
#include "SceneRenderer.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#ifndef TD_SHADER_DIR
#error "TD_SHADER_DIR is required; configure the project with CMake."
#endif

namespace {

constexpr int kWindowWidth = 1280;
constexpr int kWindowHeight = 720;

#ifndef NDEBUG
void APIENTRY ReportGlError(GLenum, GLenum type, GLuint, GLenum, GLsizei, const GLchar* message, const void*) {
    if (type == GL_DEBUG_TYPE_ERROR || type == GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR) {
        std::cerr << "OpenGL debug: " << message << '\n';
    }
}
#endif

std::filesystem::path ShaderDirectory() {
    std::wstring executable(32768, L'\0');
    const auto length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
    if (length > 0 && length < executable.size()) {
        executable.resize(length);
        const auto candidate = std::filesystem::path(executable).parent_path() / "assets" / "shaders";
        std::error_code error;
        if (std::filesystem::is_regular_file(candidate / "mesh.vert", error)) {
            return candidate;
        }
    }
    return std::filesystem::u8path(TD_SHADER_DIR);
}

struct Input {
    double scroll = 0.0;
    glm::vec2 cursor{0.0F};
    glm::vec2 orbitDelta{0.0F};
    glm::vec2 rightStart{0.0F};
    std::optional<glm::vec2> leftClick;
    bool rightDown = false;
    bool rightDragged = false;
    bool middleDown = false;
    bool rightClick = false;
    bool startDown = false;
    bool resetDown = false;
    bool overviewDown = false;
    bool escapeDown = false;
    bool fieldOverlayDown = false;
    bool pauseDown = false;
    bool speedDown = false;
    bool lighteningDown = false;
    bool retreatDown = false;
    bool partyDown = false;
    bool cinematicDown = false;
    bool debugDown = false;
    bool levelDown = false;
    bool keyboardCaptured = false;
    std::array<bool, 7> environmentDown{};

    void ClearMouse() {
        scroll = 0.0;
        orbitDelta = glm::vec2{0.0F};
        leftClick.reset();
        rightDown = rightDragged = middleDown = rightClick = false;
    }
};

bool KeyDown(GLFWwindow* window, int key) {
    return glfwGetKey(window, key) == GLFW_PRESS;
}

bool JustPressed(bool pressed, bool& previous) {
    const bool rising = pressed && !previous;
    previous = pressed;
    return rising;
}

bool GamePressed(const Input& input, bool pressed, bool& previous) {
    return JustPressed(pressed, previous) && !input.keyboardCaptured;
}

void OnScroll(GLFWwindow* window, double, double offset) {
    auto& input = *static_cast<Input*>(glfwGetWindowUserPointer(window));
    input.scroll += offset;
}

void OnCursor(GLFWwindow* window, double x, double y) {
    auto& input = *static_cast<Input*>(glfwGetWindowUserPointer(window));
    const glm::vec2 next{static_cast<float>(x), static_cast<float>(y)};
    const glm::vec2 fromPress = next - input.rightStart;
    const bool startsRightDrag = input.rightDown && !input.rightDragged &&
                                 glm::dot(fromPress, fromPress) >= 25.0F;
    if (input.middleDown || (input.rightDown && input.rightDragged)) {
        input.orbitDelta += next - input.cursor;
    } else if (startsRightDrag) {
        input.orbitDelta += fromPress;
    }
    input.rightDragged |= startsRightDrag;
    input.cursor = next;
}

void OnMouseButton(GLFWwindow* window, int button, int action, int) {
    auto& input = *static_cast<Input*>(glfwGetWindowUserPointer(window));
    double x = 0.0;
    double y = 0.0;
    glfwGetCursorPos(window, &x, &y);
    OnCursor(window, x, y);
    if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS) {
        if (!input.rightDown && !input.middleDown) {
            input.leftClick = input.cursor;
        }
    } else if (button == GLFW_MOUSE_BUTTON_RIGHT) {
        if (action == GLFW_PRESS) {
            input.rightStart = input.cursor;
            input.rightDown = true;
            input.rightDragged = input.middleDown;
        } else {
            input.rightClick |= input.rightDown && !input.rightDragged;
            input.rightDown = false;
            input.rightDragged = false;
        }
    } else if (button == GLFW_MOUSE_BUTTON_MIDDLE) {
        input.middleDown = action == GLFW_PRESS;
        if (input.middleDown && input.rightDown) {
            input.rightDragged = true;
        }
    }
}

class InputCallbacks {
public:
    InputCallbacks(GLFWwindow* window, Input& input) : m_window(window) {
        glfwSetWindowUserPointer(window, &input);
        glfwSetScrollCallback(window, OnScroll);
        glfwSetCursorPosCallback(window, OnCursor);
        glfwSetMouseButtonCallback(window, OnMouseButton);
        glfwSetWindowFocusCallback(window, [](GLFWwindow* target, int focused) {
            if (!focused) {
                static_cast<Input*>(glfwGetWindowUserPointer(target))->ClearMouse();
            }
        });
        double x = 0.0, y = 0.0;
        glfwGetCursorPos(window, &x, &y);
        OnCursor(window, x, y);
    }

    ~InputCallbacks() {
        glfwSetScrollCallback(m_window, nullptr);
        glfwSetWindowFocusCallback(m_window, nullptr);
        glfwSetMouseButtonCallback(m_window, nullptr);
        glfwSetCursorPosCallback(m_window, nullptr);
        glfwSetWindowUserPointer(m_window, nullptr);
    }
    InputCallbacks(const InputCallbacks&) = delete;
    InputCallbacks& operator=(const InputCallbacks&) = delete;

private:
    GLFWwindow* m_window;
};

void UpdateCamera(GLFWwindow* window, Input& input, Camera& camera, float deltaSeconds) {
    camera.Orbit(input.orbitDelta.x, input.orbitDelta.y);
    input.orbitDelta = glm::vec2{0.0F};

    const auto key = [&](int code) { return static_cast<float>(!input.keyboardCaptured && KeyDown(window, code)); };
    const float right = key(GLFW_KEY_D) - key(GLFW_KEY_A);
    const float forward = key(GLFW_KEY_W) - key(GLFW_KEY_S);
    camera.Pan(right, forward, deltaSeconds);

    const float zoomKeys = key(GLFW_KEY_E) - key(GLFW_KEY_Q);
    camera.Zoom(zoomKeys * deltaSeconds + static_cast<float>(input.scroll) * 0.15F);
    input.scroll = 0.0;

    camera.Update(deltaSeconds);
}

const char* PlacementMessage(Game::Placement placement) {
    switch (placement) {
        case Game::Placement::Allowed: return "Tower placed";
        case Game::Placement::OutsideMap: return "Select a highlighted build tile";
        case Game::Placement::Blocked: return "This tile cannot be built on";
        case Game::Placement::Occupied: return "A tower already occupies this tile";
        case Game::Placement::WrongHeight: return "Blue needs ground | Orange needs high ground";
        case Game::Placement::Dark: return "Deploy in light | Start near the beacon";
        case Game::Placement::GameOver: return "Match ended. Press R to restart";
        case Game::Placement::NoSelection: return "Select a tower card";
        case Game::Placement::InsufficientCost: return "Insufficient deployment cost";
        case Game::Placement::Redeploying: return "Tower card is on cooldown";
        case Game::Placement::BoxSiteRequired: return "Boxes require a road tile with gold marks";
        case Game::Placement::NoBoxes: return "Box limit reached | Retreat a box to free a slot";
        case Game::Placement::EnemyOccupied: return "An enemy occupies this tile";
        case Game::Placement::RouteBlocked: return "Box blocked: an enemy would lose its route to the base";
        case Game::Placement::WaterRequired: return "Float pads need rising water above a low tile";
        case Game::Placement::PadSiteRequired: return "Float pads need flooded ground, road or a pit";
    }
    return "";
}

const char* PhaseMessage(Game::Phase phase) {
    switch (phase) {
        case Game::Phase::Build: return "BUILD | Space / Enter start";
        case Game::Phase::Wave: return "WAVE";
        case Game::Phase::Intermission: return "INTERMISSION";
        case Game::Phase::Victory: return "VICTORY | R restart";
        case Game::Phase::Defeat: return "DEFEAT | R restart";
    }
    return "";
}

const char* DeploymentMessage(const Deployment& deployment) {
    switch (deployment.Stage()) {
        case DeploymentStage::Idle: return "Choose a tower or box card";
        case DeploymentStage::HoverGhost:
            return deployment.Preset() == TowerPreset::Fan ? "Pick a high tile or float pad"
                                                            : "Pick a ground tile, road tile or float pad";
        case DeploymentStage::ChoosingDirection: return "Aim around the tile | LMB confirm | RMB back";
        case DeploymentStage::InspectingTower: return "Inspecting tower | X retreat | Esc close";
        case DeploymentStage::BoxHover: return "Box | Pick a marked road tile";
        case DeploymentStage::InspectingBox: return "Inspecting box | X retreat | Esc close";
        case DeploymentStage::PadHover: return "Float pad | Pick flooded ground, road or a pit";
        case DeploymentStage::InspectingPad: return "Inspecting float pad | Deploy either tower on it";
        case DeploymentStage::InspectingPillar: return "Inspecting pillar | Towers can target its cell";
        case DeploymentStage::InspectingRock: return "Inspecting rock | X clear road | Esc close";
        case DeploymentStage::InspectingEnemy: return "Inspecting enemy | Esc close";
        case DeploymentStage::InspectingFloor: return "Inspecting terrain | Esc close";
    }
    return "";
}

bool MatchEnded(const Game& game) {
    return game.GetPhase() == Game::Phase::Victory || game.GetPhase() == Game::Phase::Defeat;
}

void UpdateEnvironmentKeys(GLFWwindow* window, Input& input, Game& game) {
    if (GamePressed(input, KeyDown(window, GLFW_KEY_0), input.environmentDown[0])) {
        game.ResumeEnvironmentSchedule();
    }
    constexpr std::array states{EnvironmentState::Normal, EnvironmentState::Tide,
                                EnvironmentState::Tide, EnvironmentState::Darkness,
                                EnvironmentState::Freeze, EnvironmentState::OriginiumStorm};
    for (std::size_t i = 0; i < states.size(); ++i) {
        const int key = GLFW_KEY_1 + static_cast<int>(i);
        if (GamePressed(input, KeyDown(window, key), input.environmentDown[i + 1])) {
            game.ForceEnvironment(states[i], key == GLFW_KEY_3 ? TideDirection::Ebbing
                                                              : TideDirection::Rising);
        }
    }
}

const char* EnvironmentMessage(const Environment& environment) {
    switch (environment.State()) {
        case EnvironmentState::Normal: return "NORMAL";
        case EnvironmentState::Tide:
            return environment.Tide() == TideDirection::Rising ? "HIGH TIDE" : "LOW TIDE";
        case EnvironmentState::Darkness: return "DARKNESS";
        case EnvironmentState::Freeze: return "FREEZE";
        case EnvironmentState::OriginiumStorm: return "ORIGINIUM STORM";
    }
    return "";
}

void UpdateTitle(GLFWwindow* window, const Game& game, const Deployment& deployment, const char* notice,
                 bool showFields, const char* partyStatus, std::string& previous) {
    std::string title = "3D Tower Defense | ";
    title += PhaseMessage(game.GetPhase());
    title += game.GetEnvironment().IsAutomatic() ? " | AUTO " : " | MANUAL ";
    title += EnvironmentMessage(game.GetEnvironment());
    if (game.GetEnvironment().State() == EnvironmentState::OriginiumStorm) {
        title += showFields ? " | V wind on" : " | V wind off";
        if (!game.Towers().empty()) {
            const auto weakest = std::min_element(game.Towers().begin(), game.Towers().end(),
                [](const Game::Tower& a, const Game::Tower& b) { return a.health < b.health; });
            title += " | Min tower HP " + std::to_string(weakest->health);
        }
    }
    if (showFields) {
        title += " | Routes on";
    }
    if (game.DemoLightening()) {
        title += " | L: weight 2 lightened";
    }
    title += game.IsPaused() ? " | PAUSED" : (game.Speed() == 1 ? " | 1x" : " | 2x");
    if (notice != nullptr) {
        title += " | ";
        title += notice;
    } else if (!MatchEnded(game)) {
        title += " | ";
        title += DeploymentMessage(deployment);
    }
    if (const char* terrain = game.TerrainNotice()) {
        title += " | ";
        title += terrain;
    }
    if (partyStatus) {
        title += " | ";
        title += partyStatus;
    }
    if (title != previous) {
        glfwSetWindowTitle(window, title.c_str());
        previous = title;
    }
}

void Run(GLFWwindow* window) {
    char profileEnv[1024]{};
    DWORD profileLength = GetEnvironmentVariableA("TD_STEP13B_BENCH", profileEnv, sizeof(profileEnv));
    const bool profileStep13b = profileLength > 0 && profileLength < sizeof(profileEnv);
    bool profileStep13a = false;
    bool profileStep12b = false;
    bool profileStep12a = false;
    bool profileStep11b = false;
    bool profileStep11a = false;
    bool profileStep10b = false;
    bool profileStep10a = false;
    bool profileStep9b = false;
    bool profileStep9a = false;
    if (!profileStep13b) {
        profileLength = GetEnvironmentVariableA("TD_STEP13A_BENCH", profileEnv, sizeof(profileEnv));
        profileStep13a = profileLength > 0 && profileLength < sizeof(profileEnv);
    }
    if (!profileStep13b && !profileStep13a) {
        profileLength = GetEnvironmentVariableA("TD_STEP12B_BENCH", profileEnv, sizeof(profileEnv));
        profileStep12b = profileLength > 0 && profileLength < sizeof(profileEnv);
    }
    if (!profileStep13b && !profileStep13a && !profileStep12b) {
        profileLength = GetEnvironmentVariableA("TD_STEP12A_BENCH", profileEnv, sizeof(profileEnv));
        profileStep12a = profileLength > 0 && profileLength < sizeof(profileEnv);
    }
    if (!profileStep13b && !profileStep13a && !profileStep12b && !profileStep12a) {
        profileLength = GetEnvironmentVariableA("TD_STEP11B_BENCH", profileEnv, sizeof(profileEnv));
        profileStep11b = profileLength > 0 && profileLength < sizeof(profileEnv);
    }
    if (!profileStep13b && !profileStep13a && !profileStep12b && !profileStep12a && !profileStep11b) {
        profileLength = GetEnvironmentVariableA("TD_STEP11A_BENCH", profileEnv, sizeof(profileEnv));
        profileStep11a = profileLength > 0 && profileLength < sizeof(profileEnv);
    }
    if (!profileStep13b && !profileStep13a && !profileStep12b && !profileStep12a && !profileStep11b && !profileStep11a) {
        profileLength = GetEnvironmentVariableA("TD_STEP10B_BENCH", profileEnv, sizeof(profileEnv));
        profileStep10b = profileLength > 0 && profileLength < sizeof(profileEnv);
    }
    if (!profileStep13b && !profileStep13a && !profileStep12b && !profileStep12a && !profileStep11b && !profileStep11a && !profileStep10b) {
        profileLength = GetEnvironmentVariableA("TD_STEP10A_BENCH", profileEnv, sizeof(profileEnv));
        profileStep10a = profileLength > 0 && profileLength < sizeof(profileEnv);
    }
    if (!profileStep13b && !profileStep13a && !profileStep12b && !profileStep12a && !profileStep11b && !profileStep11a && !profileStep10b && !profileStep10a) {
        profileLength = GetEnvironmentVariableA("TD_STEP9B_BENCH", profileEnv, sizeof(profileEnv));
        profileStep9b = profileLength > 0 && profileLength < sizeof(profileEnv);
    }
    if (!profileStep13b && !profileStep13a && !profileStep12b && !profileStep12a && !profileStep11b && !profileStep11a && !profileStep10b && !profileStep10a && !profileStep9b) {
        profileLength = GetEnvironmentVariableA("TD_STEP9A_BENCH", profileEnv, sizeof(profileEnv));
        profileStep9a = profileLength > 0 && profileLength < sizeof(profileEnv);
    }
    if (!profileStep13b && !profileStep13a && !profileStep12b && !profileStep12a && !profileStep11b && !profileStep11a && !profileStep10b && !profileStep10a && !profileStep9b && !profileStep9a) {
        profileLength = GetEnvironmentVariableA("TD_STEP8B_BENCH", profileEnv, sizeof(profileEnv));
    }
    if (profileLength == 0) {
        profileLength = GetEnvironmentVariableA("TD_STEP6A_BENCH", profileEnv, sizeof(profileEnv));
    }
    char vxgiProfilePath[1024]{};
    const DWORD vxgiLength = GetEnvironmentVariableA("TD_STEP14A_BENCH", vxgiProfilePath, sizeof(vxgiProfilePath));
    const bool profileStep14a = vxgiLength > 0 && vxgiLength < sizeof(vxgiProfilePath);
    char directionalProfilePath[1024]{};
    const DWORD directionalLength = GetEnvironmentVariableA("TD_STEP16B_BENCH", directionalProfilePath, sizeof(directionalProfilePath));
    const bool profileStep16b = directionalLength > 0 && directionalLength < sizeof(directionalProfilePath);
    const bool profileVxgi = profileStep14a || profileStep16b;
    char cloudProfilePath[1024]{};
    const DWORD cloudLength = GetEnvironmentVariableA("TD_STEP14B_BENCH", cloudProfilePath, sizeof(cloudProfilePath));
    const bool profileStep14b = cloudLength > 0 && cloudLength < sizeof(cloudProfilePath);
    char ltcProfilePath[1024]{};
    const DWORD ltcLength = GetEnvironmentVariableA("TD_STEP14C_BENCH", ltcProfilePath, sizeof(ltcProfilePath));
    const bool profileStep14c = ltcLength > 0 && ltcLength < sizeof(ltcProfilePath);
    char vfxProfilePath[1024]{};
    const DWORD vfxLength = GetEnvironmentVariableA("TD_STEP15_BENCH", vfxProfilePath, sizeof(vfxProfilePath));
    const bool profileStep15 = vfxLength > 0 && vfxLength < sizeof(vfxProfilePath);
    char temporalProfilePath[1024]{};
    const DWORD temporalLength = GetEnvironmentVariableA("TD_STEP16A_BENCH", temporalProfilePath, sizeof(temporalProfilePath));
    const bool profileStep16a = temporalLength > 0 && temporalLength < sizeof(temporalProfilePath);
    char fungiProfilePath[1024]{};
    const DWORD fungiLength = GetEnvironmentVariableA("TD_STEP18_BENCH", fungiProfilePath, sizeof(fungiProfilePath));
    const bool profileStep18 = fungiLength > 0 && fungiLength < sizeof(fungiProfilePath);
    char portalProfilePath[1024]{};
    const DWORD portalLength = GetEnvironmentVariableA("TD_STEP19_BENCH", portalProfilePath, sizeof(portalProfilePath));
    const bool profileStep19 = portalLength > 0 && portalLength < sizeof(portalProfilePath);
    char ssssProfilePath[1024]{};
    const DWORD ssssLength = GetEnvironmentVariableA("TD_STEP20A_BENCH", ssssProfilePath, sizeof(ssssProfilePath));
    const bool profileStep20a = ssssLength > 0 && ssssLength < sizeof(ssssProfilePath);
    const bool profileDam = profileStep18 || profileStep19 || profileStep20a;
    char temporalCapturePath[1024]{};
    const DWORD temporalCaptureLength = GetEnvironmentVariableA("TD_STEP16A_CAPTURE", temporalCapturePath, sizeof(temporalCapturePath));
    const bool captureStep16a = profileStep16a && temporalCaptureLength > 0 && temporalCaptureLength < sizeof(temporalCapturePath);
    char temporalCaseEnv[4]{};
    const DWORD temporalCaseLength = GetEnvironmentVariableA("TD_STEP16A_CASE", temporalCaseEnv, sizeof(temporalCaseEnv));
    const int temporalCase = captureStep16a && temporalCaseLength == 1 && temporalCaseEnv[0] >= '0' && temporalCaseEnv[0] <= '3'
        ? temporalCaseEnv[0] - '0' : -1;
    char temporalViewEnv[16]{};
    const DWORD temporalViewLength = GetEnvironmentVariableA("TD_STEP16A_VIEW", temporalViewEnv, sizeof(temporalViewEnv));
    const std::string temporalView = captureStep16a && temporalViewLength < sizeof(temporalViewEnv) ? temporalViewEnv : "";
    const std::filesystem::path temporalCaptureDir = captureStep16a ? temporalCapturePath : "";
    const std::string bench6aCsvPath = profileStep20a ? std::string(ssssProfilePath, ssssLength)
        : profileStep19 ? std::string(portalProfilePath, portalLength)
        : profileStep18 ? std::string(fungiProfilePath, fungiLength)
        : profileStep16a ? std::string(temporalProfilePath, temporalLength)
        : profileStep15 ? std::string(vfxProfilePath, vfxLength)
        : profileStep14c ? std::string(ltcProfilePath, ltcLength)
        : profileStep14b ? std::string(cloudProfilePath, cloudLength)
        : profileStep16b ? std::string(directionalProfilePath, directionalLength)
        : profileStep14a ? std::string(vxgiProfilePath, vxgiLength)
        : (profileLength > 0 && profileLength < sizeof(profileEnv) ? std::string(profileEnv, profileLength) : std::string());
    char initPresetEnv[64]{};
    const DWORD initPresetLength = GetEnvironmentVariableA("TD_INIT_PRESET", initPresetEnv, sizeof(initPresetEnv));
    const std::string initPreset = initPresetLength > 0 && initPresetLength < sizeof(initPresetEnv)
        ? std::string(initPresetEnv, initPresetLength) : std::string();
    const bool thinWallDemo = initPreset == "step16b_thin_wall" || initPreset == "step16b_offscreen";
    char thinWallOutput[1024]{};
    const DWORD thinWallLength = GetEnvironmentVariableA("TD_STEP16B_CAPTURE", thinWallOutput, sizeof(thinWallOutput));
    const bool captureThinWall = thinWallDemo && thinWallLength > 0 && thinWallLength < sizeof(thinWallOutput);
    const std::filesystem::path thinWallDir = captureThinWall ? thinWallOutput : "";
    int thinWallFrame = 0;
    const bool vxgiDemo = initPreset == "step14a_offscreen" || initPreset == "step14a_no_source";
    const bool ltcDemo = initPreset == "step14c_tide" || initPreset == "step14c_only" ||
                         initPreset == "step14c_calibration";
    const bool vfxDemo = initPreset == "step15_battle" || initPreset == "step15_cinema";
    const bool fungiDemo = initPreset == "step18_overview" || initPreset == "step18_jelly_closeup" ||
                           initPreset == "step18_glass_closeup" || initPreset == "step18_thin_wall_vxgi" ||
                           initPreset == "step18_f9_tour" ||
                           initPreset == "step19_overview" || initPreset == "step19_portal_oblique_on" ||
                           initPreset == "step19_portal_oblique_off" || initPreset == "step19_portal_b_east" ||
                           initPreset == "step19_routes_v" || initPreset == "step19_f9_tour" ||
                           initPreset == "step19_emissive_debug" ||
                           initPreset == "step20a_giant_ssss_on" || initPreset == "step20a_giant_ssss_off" ||
                           initPreset == "step20a_sss_mask" || initPreset == "step20a_sss_delta" ||
                           initPreset == "step20a_emissive_rt2";
    Game game(bench6aCsvPath.empty() && !vxgiDemo && !ltcDemo && !vfxDemo && !fungiDemo ? Game::kInitialCost : Game::kMaxCost);
    Deployment deployment;
    const MapGrid& grid = game.Grid();
    Camera camera;
    CinematicCamera cinematic;
    CinematicControls cinematicControls;
    glm::vec3 boundsMin = grid.Min();
    boundsMin.y = MapGrid::kBaseHeight;
    camera.SetBounds(boundsMin, grid.Max() + glm::vec3{0.0F, 0.8F, 0.0F});

    const auto shaderDir = ShaderDirectory();
    std::filesystem::path hdr;
    std::wstring hdrSetting(32768, L'\0');
    const auto hdrLength = GetEnvironmentVariableW(L"TD_HDR_ENV", hdrSetting.data(), static_cast<DWORD>(hdrSetting.size()));
    if (hdrLength > 0 && hdrLength < hdrSetting.size()) {
        hdrSetting.resize(hdrLength);
        hdr = hdrSetting;
    }
    char replayScenario[64]{};
    if (const DWORD sceneLength = GetEnvironmentVariableA("TD_STEP17_SCENE", replayScenario, sizeof(replayScenario))) {
        char replayVariant[64]{};
        std::wstring replayOutput(32768, L'\0');
        const DWORD variantLength = GetEnvironmentVariableA("TD_STEP17_VARIANT", replayVariant, sizeof(replayVariant));
        const DWORD outputLength = GetEnvironmentVariableW(L"TD_STEP17_OUTPUT", replayOutput.data(),
                                                            static_cast<DWORD>(replayOutput.size()));
        if (sceneLength >= sizeof(replayScenario) || variantLength == 0 || variantLength >= sizeof(replayVariant) ||
            outputLength == 0 || outputLength >= replayOutput.size()) {
            throw std::invalid_argument("Invalid Step 17 scene, variant or output parameter.");
        }
        replayOutput.resize(outputLength);
        const bool histogram = GetEnvironmentVariableA("TD_STEP17_HISTOGRAM", nullptr, 0) > 0;
        RunRenderingBenchmark(window, shaderDir, hdr, replayScenario, replayVariant, replayOutput, histogram);
        return;
    }
    PartyMode party(shaderDir.parent_path() / "audio");
    SceneRenderer renderer(shaderDir, hdr, grid);
    GpuTimer gpuTimer;
    RenderSettings renderSettings;
    ApplyQualityPreset(renderSettings, QualityPreset::HighPerformance);
    Input input;
    InputCallbacks inputCallbacks(window, input);
    // Install the ImGui callbacks after the game callbacks so its GLFW backend can chain them.
    RenderDebugPanel renderDebug(window);
    char f1DemoEnv[64]{};
    const DWORD f1DemoLen = GetEnvironmentVariableA("TD_F1_DEMO", f1DemoEnv, sizeof(f1DemoEnv));
    const std::string f1Demo = (f1DemoLen > 0 && f1DemoLen < sizeof(f1DemoEnv))
        ? std::string(f1DemoEnv, f1DemoLen) : std::string();
    if (!f1Demo.empty()) {
        renderDebug.SetVisible(true);
        if (f1Demo == "expert0") renderDebug.SetExpertMode(true, 0);
        else if (f1Demo == "expert1") renderDebug.SetExpertMode(true, 1);
        else if (f1Demo == "expert2") renderDebug.SetExpertMode(true, 2);
        else if (f1Demo == "expert3") renderDebug.SetExpertMode(true, 3);
    }

    std::cout << "WASD move | Q/E or wheel zoom | RMB/MMB drag rotate | F overview\n"
                 "LMB card, tile, then direction | RMB click backs up | Esc cancels or exits\n"
                 "Space start/pause/resume | Enter start | T speed | R restart | L lighten weight 2 | F8 party mode\n"
                 "Click a placed tower or box to inspect it | X/Delete retreat | F1 rendering debug | F2 switch level | F9 cinematic\n"
                 "0 automatic | 1 normal | 2 rise | 3 ebb | 4 darkness | 5 freeze | 6 storm | V routes/wind\n";
    std::string title;
    const char* notice = nullptr;
    float noticeTime = 0.0F;
    std::optional<TileCoord> cameraSelection;
    bool showFields = false;
    double previousTime = glfwGetTime();

    if (!bench6aCsvPath.empty()) {
        glfwSwapInterval(0);
        glfwSetWindowSize(window, 1280, 880);
    }
    struct Bench6aCase {
        std::string label;
        QualityPreset preset;
        EnvironmentState env;
        bool maximize;
        bool dynamicSun = false;
        VolumetricMode volOverride = VolumetricMode::Froxel3D;
        bool useVolOverride = false;
        bool useMdiOverride = false;
        bool mdiEnabled = true;
        int stressInstances = 0;
        bool wetEbbScenario = false;
        bool lowAngleOcc = false;
        bool useSsrOverride = false;
        SsrTraceMode ssrMode = SsrTraceMode::HiZ13B;
        GiMode giMode = GiMode::Ssgi;
        float sunElevation = 49.3F;
        bool enableLtc = false;
        bool step16aEnabled = false;
        VxgiFilter vxgiFilter = VxgiFilter::Isotropic;
        bool ssssEnabled = true;
    };
    const auto buildVfxScene = [&] {
        game.ForceEnvironment(EnvironmentState::Normal);
        game.PlaceTower({{7, 5}, TowerPreset::Line, Facing::North});
        game.PlaceTower({{2, 4}, TowerPreset::Fan, Facing::South});
        game.PlaceTower({{1, 4}, TowerPreset::Push, Facing::South});
        game.PlaceTower({{1, 7}, TowerPreset::Pull, Facing::North});
        game.PlaceTower({{3, 5}, TowerPreset::Slow, Facing::West});
        game.ForceEnvironment(EnvironmentState::Freeze);
        for (const TileCoord cell : {TileCoord{3,4}, {4,4}, {4,5}, {5,5}, {5,4}, {6,2}}) {
            game.PlaceTower({cell, TowerPreset::Line, Facing::West});
        }
        game.StartWave();
        for (int i = 0; i < 85; ++i) game.Update(1.0F / 60.0F);
        camera.ReturnToOverview();
        camera.Update(1.0F);
        camera.FocusOn(glm::vec3{-3.7F, 0.45F, 0.85F});
        camera.Update(1.0F);
        camera.Orbit(0.0F, -40.0F);
    };
    const bool profileCombat = profileStep15 || profileStep16a;
    const std::vector<Bench6aCase> bench6aCases = profileStep20a
        ? [] {
            std::vector<Bench6aCase> cases;
            for (const auto preset : {QualityPreset::HighPerformance, QualityPreset::ShowcaseUltra}) {
                for (const bool ssss : {false, true}) {
                    Bench6aCase c;
                    c.label = preset == QualityPreset::HighPerformance ? "High / Fungi Old Dam" : "Showcase Ultra / Fungi Old Dam";
                    c.label += ssss ? " / SSSS On / 2.5K" : " / SSSS Off / 2.5K";
                    c.preset = preset;
                    c.env = EnvironmentState::Normal;
                    c.maximize = true;
                    c.ssssEnabled = ssss;
                    cases.push_back(c);
                }
            }
            return cases;
          }()
        : profileDam
        ? std::vector<Bench6aCase>{
            {profileStep19 ? "High / Fungi Old Dam 3-Tier + 4 Portals / 2.5K" : "High / Fungi Old Dam / 2.5K",
             QualityPreset::HighPerformance, EnvironmentState::Normal, true},
            {profileStep19 ? "Showcase Ultra / Fungi Old Dam 3-Tier + 4 Portals / 2.5K" : "Showcase Ultra / Fungi Old Dam / 2.5K",
             QualityPreset::ShowcaseUltra, EnvironmentState::Normal, true},
          }
        : profileStep16a
        ? [&] {
            std::vector<Bench6aCase> cases;
            for (const auto preset : {QualityPreset::HighPerformance, QualityPreset::ShowcaseUltra}) {
                for (const bool enabled : {false, true}) {
                    Bench6aCase c;
                    c.label = preset == QualityPreset::HighPerformance ? "High" : "Showcase Ultra";
                    c.label += enabled ? " / On" : " / Off";
                    c.preset = preset;
                    c.env = EnvironmentState::Freeze;
                    c.maximize = !captureStep16a;
                    c.step16aEnabled = enabled;
                    cases.push_back(c);
                }
            }
            return cases;
          }()
        : profileStep15
        ? std::vector<Bench6aCase>{
            {"High / Combat & Ice", QualityPreset::HighPerformance, EnvironmentState::Freeze, true},
            {"Showcase Ultra / Combat & Ice", QualityPreset::ShowcaseUltra, EnvironmentState::Freeze, true},
          }
        : profileStep14c
        ? [] {
            std::vector<Bench6aCase> cases;
            for (const auto preset : {QualityPreset::HighPerformance, QualityPreset::ShowcaseUltra}) {
                for (bool ltc : {false, true}) {
                    Bench6aCase c;
                    c.label = preset == QualityPreset::HighPerformance ? "High" : "Showcase Ultra";
                    c.label += ltc ? " / LTC On" : " / LTC Off";
                    c.env = EnvironmentState::Tide;
                    c.preset = preset;
                    c.maximize = true;
                    c.enableLtc = ltc;
                    cases.push_back(c);
                }
            }
            return cases;
          }()
        : profileStep14b
        ? [] {
            std::vector<Bench6aCase> cases;
            for (const auto preset : {QualityPreset::HighPerformance, QualityPreset::ShowcaseUltra}) {
                for (int scenario = 0; scenario < 3; ++scenario) {
                    Bench6aCase c;
                    c.label = preset == QualityPreset::HighPerformance ? "High" : "Showcase Ultra";
                    c.label += scenario == 0 ? " / Midday" : (scenario == 1 ? " / Sunset 8 deg" : " / Originium Storm");
                    c.env = scenario == 2 ? EnvironmentState::OriginiumStorm : EnvironmentState::Normal;
                    c.sunElevation = scenario == 1 ? 8.0F : 65.0F;
                    c.preset = preset;
                    c.maximize = true;
                    cases.push_back(c);
                }
            }
            return cases;
          }()
        : profileStep16b
        ? [] {
            std::vector<Bench6aCase> cases;
            for (const auto preset : {QualityPreset::HighPerformance, QualityPreset::ShowcaseUltra}) {
                for (const auto filter : {VxgiFilter::Isotropic, VxgiFilter::Directional}) {
                    Bench6aCase c;
                    c.label = preset == QualityPreset::HighPerformance ? "High" : "Showcase Ultra";
                    c.label += filter == VxgiFilter::Isotropic ? " / Isotropic 14A" : " / Directional 16B";
                    c.preset = preset;
                    c.env = EnvironmentState::Normal;
                    c.maximize = true;
                    c.giMode = GiMode::Vxgi;
                    c.vxgiFilter = filter;
                    cases.push_back(c);
                }
            }
            return cases;
          }()
        : profileStep14a
        ? [] {
            std::vector<Bench6aCase> cases;
            for (const auto preset : {QualityPreset::HighPerformance, QualityPreset::ShowcaseUltra}) {
                for (const auto mode : {GiMode::Ssgi, GiMode::Vxgi}) {
                    Bench6aCase c;
                    c.label = preset == QualityPreset::HighPerformance ? "High" : "Showcase Ultra";
                    c.label += mode == GiMode::Ssgi ? " / SSGI 9A" : " / VXGI 14A";
                    c.preset = preset;
                    c.env = EnvironmentState::Normal;
                    c.maximize = true;
                    c.giMode = mode;
                    cases.push_back(c);
                }
            }
            return cases;
          }()
        : profileStep13b
        ? [] {
            // Four paired SSR comparisons per preset with the same deterministic tide and camera state.
            std::vector<Bench6aCase> cases;
            for (const auto preset : {QualityPreset::HighPerformance, QualityPreset::ShowcaseUltra}) {
                for (const bool lowAngle : {false, true}) {
                    for (const int stress : {0, 2048}) {
                        for (const auto mode : {SsrTraceMode::Exponential7A, SsrTraceMode::HiZ13B}) {
                            Bench6aCase c;
                            c.label = preset == QualityPreset::HighPerformance ? "High" : "Ultra";
                            c.label += lowAngle ? " / Low angle" : " / Overview";
                            c.label += stress ? " / 2048 Stress" : " / 0 Stress";
                            c.label += mode == SsrTraceMode::HiZ13B ? " / SSR 13B Hi-Z" : " / SSR 7A";
                            c.preset = preset;
                            c.env = EnvironmentState::Tide;
                            c.maximize = true;
                            c.useMdiOverride = true;
                            c.stressInstances = stress;
                            c.wetEbbScenario = true;
                            c.lowAngleOcc = lowAngle;
                            c.useSsrOverride = true;
                            c.ssrMode = mode;
                            cases.push_back(c);
                        }
                    }
                }
            }
            return cases;
          }()
        : (profileStep13a
        ? std::vector<Bench6aCase>{
            {"High / Terrain PBR Dry / 2.5K", QualityPreset::HighPerformance, EnvironmentState::Normal, true, false, VolumetricMode::Froxel3D, false, false, true, 0, false},
            {"High / Terrain PBR Wet Tide-Ebb / 2.5K", QualityPreset::HighPerformance, EnvironmentState::Tide, true, false, VolumetricMode::Froxel3D, false, false, true, 0, true},
            {"Showcase Ultra / Terrain PBR Dry / 2.5K", QualityPreset::ShowcaseUltra, EnvironmentState::Normal, true, false, VolumetricMode::Froxel3D, false, false, true, 0, false},
            {"Showcase Ultra / Terrain PBR Wet Tide-Ebb / 2.5K", QualityPreset::ShowcaseUltra, EnvironmentState::Tide, true, false, VolumetricMode::Froxel3D, false, false, true, 0, true},
          }
        : (profileStep12b
        ? std::vector<Bench6aCase>{
            {"High / CPU Textured / 0 Stress / 2.5K", QualityPreset::HighPerformance, EnvironmentState::Normal, true, false, VolumetricMode::Froxel3D, false, true, false, 0},
            {"High / MDI TexArray / 0 Stress / 2.5K", QualityPreset::HighPerformance, EnvironmentState::Normal, true, false, VolumetricMode::Froxel3D, false, true, true, 0},
            {"High / CPU Textured / 2048 Stress / 2.5K", QualityPreset::HighPerformance, EnvironmentState::Normal, true, false, VolumetricMode::Froxel3D, false, true, false, 2048},
            {"High / MDI TexArray / 2048 Stress / 2.5K", QualityPreset::HighPerformance, EnvironmentState::Normal, true, false, VolumetricMode::Froxel3D, false, true, true, 2048},
            {"Ultra / CPU Textured / 0 Stress / 2.5K", QualityPreset::ShowcaseUltra, EnvironmentState::Normal, true, false, VolumetricMode::Froxel3D, false, true, false, 0},
            {"Ultra / MDI TexArray / 0 Stress / 2.5K", QualityPreset::ShowcaseUltra, EnvironmentState::Normal, true, false, VolumetricMode::Froxel3D, false, true, true, 0},
            {"Ultra / CPU Textured / 2048 Stress / 2.5K", QualityPreset::ShowcaseUltra, EnvironmentState::Normal, true, false, VolumetricMode::Froxel3D, false, true, false, 2048},
            {"Ultra / MDI TexArray / 2048 Stress / 2.5K", QualityPreset::ShowcaseUltra, EnvironmentState::Normal, true, false, VolumetricMode::Froxel3D, false, true, true, 2048},
          }
        : (profileStep12a
        ? std::vector<Bench6aCase>{
            {"High / CPU Per-Object / 0 Stress / 2.5K", QualityPreset::HighPerformance, EnvironmentState::Normal, true, false, VolumetricMode::Froxel3D, false, true, false, 0},
            {"High / GPU-Driven MDI / 0 Stress / 2.5K", QualityPreset::HighPerformance, EnvironmentState::Normal, true, false, VolumetricMode::Froxel3D, false, true, true, 0},
            {"High / CPU Per-Object / 2048 Stress / 2.5K", QualityPreset::HighPerformance, EnvironmentState::Normal, true, false, VolumetricMode::Froxel3D, false, true, false, 2048},
            {"High / GPU-Driven MDI / 2048 Stress / 2.5K", QualityPreset::HighPerformance, EnvironmentState::Normal, true, false, VolumetricMode::Froxel3D, false, true, true, 2048},
          }
        : (profileStep11b
        ? std::vector<Bench6aCase>{
            {"High / Froxel 3D / Darkness / 2.5K", QualityPreset::HighPerformance, EnvironmentState::Darkness, true, false, VolumetricMode::Froxel3D, true},
            {"High / ScreenSpace 7B / Darkness / 2.5K", QualityPreset::HighPerformance, EnvironmentState::Darkness, true, false, VolumetricMode::ScreenSpace7B, true},
            {"High / Froxel 3D / Storm / 2.5K", QualityPreset::HighPerformance, EnvironmentState::OriginiumStorm, true, false, VolumetricMode::Froxel3D, true},
            {"Showcase Ultra / Froxel 3D / Darkness / 2.5K", QualityPreset::ShowcaseUltra, EnvironmentState::Darkness, true, false, VolumetricMode::Froxel3D, true},
            {"Showcase Ultra / ScreenSpace 7B / Darkness / 2.5K", QualityPreset::ShowcaseUltra, EnvironmentState::Darkness, true, false, VolumetricMode::ScreenSpace7B, true},
            {"Showcase Ultra / Froxel 3D / Storm / 2.5K", QualityPreset::ShowcaseUltra, EnvironmentState::OriginiumStorm, true, false, VolumetricMode::Froxel3D, true},
          }
        : (profileStep11a
        ? std::vector<Bench6aCase>{
            {"High / Step 11A (Static Sun) / 2.5K", QualityPreset::HighPerformance, EnvironmentState::Normal, true, false},
            {"High / Step 11A (Dynamic Sun Rebake) / 2.5K", QualityPreset::HighPerformance, EnvironmentState::Normal, true, true},
            {"Showcase Ultra / Step 11A (Static Sun) / 2.5K", QualityPreset::ShowcaseUltra, EnvironmentState::Normal, true, false},
            {"Showcase Ultra / Step 11A (Dynamic Sun Rebake) / 2.5K", QualityPreset::ShowcaseUltra, EnvironmentState::Normal, true, true},
          }
        : std::vector<Bench6aCase>{
            {"High (Perf) / Darkness + SpotShadows + Focus DoF / 2.5K", QualityPreset::HighPerformance, EnvironmentState::Darkness, true, false},
            {"Showcase Ultra / Darkness + SpotShadows + Focus DoF / 2.5K", QualityPreset::ShowcaseUltra, EnvironmentState::Darkness, true, false},
          })))));
    if (captureStep16a) std::filesystem::create_directories(temporalCaptureDir);
    std::size_t bench6aIndex = temporalCase >= 0 ? static_cast<std::size_t>(temporalCase) : 0;
    const std::size_t bench6aEnd = temporalCase >= 0 ? bench6aIndex + 1 : bench6aCases.size();
    int bench6aFrame = 0;
    bool bench6aConfigured = false;
    bool benchTowersPlaced = false;
    std::vector<double> b6Atmo, b6GpuCull, b6Shadow, b6SpotShadow, b6Geom, b6HiZ, b6Decal, b6Cull, b6Ssao, b6Def, b6Sky, b6Ssr, b6Ssgi, b6Fluid,
        b6Water, b6Vol, b6Dof, b6Taa, b6Mb, b6Ae, b6Bloom, b6Pres, b6Fxaa, b6Over, b6Total, b6Frame;
    std::vector<double> vxgiInjectSamples, vxgiTraceSamples, cloudSamples, cloudShadowSamples;
    std::vector<double> vfxComputeSamples, wboitSamples, portalSamples, ssssSamples;
    std::ofstream bench6aOut;
    if (!bench6aCsvPath.empty()) {
        bench6aOut.open(bench6aCsvPath);
        if (!bench6aOut) {
            throw std::runtime_error("Could not open the rendering profile output.");
        }
        bench6aOut << "Scenario,Res,RenderRes,Towers,SpotSlots,Shadow,SpotShadow,Geometry,TileCull,SSAO,DeferredLight,Skybox,SSR,FluidSim,Water,Volumetric,Dof,Bloom,Present,FXAA,Overlay,TotalGPU,Frame_ms,FPS";
        if (profileDam) {
            bench6aOut << ",SsgiPass,TaaPass,MotionBlurPass,AutoExposurePass,DecalPass,AtmospherePass,GpuCullPass,HiZBuildPass,VxgiInjectPass,VxgiTracePass,CloudPass,CloudShadowPass,VfxComputePass,WboitPass,PortalPass,SsssPass,StaticDrawCalls,TotalSubmeshInst,VisibleSubmeshInst\n";
        } else if (profileStep16a) {
            bench6aOut << ",TaaPass,SsrPass,Step16A\n";
        } else if (profileStep15) {
            bench6aOut << ",VfxComputePass,WboitPass,FrozenTowers\n";
        } else if (profileStep14c) {
            bench6aOut << ",LtcAreaLights\n";
        } else if (profileStep14b) {
            bench6aOut << ",CloudPass,CloudShadowPass\n";
        } else if (profileStep16b) {
            bench6aOut << ",VxgiInjectPass,VxgiTracePass,VoxelMiB\n";
        } else if (profileStep14a) {
            bench6aOut << ",SsgiPass,VxgiInjectPass,VxgiTracePass\n";
        } else if (profileStep13b) {
            bench6aOut << ",SsgiPass,TaaPass,MotionBlurPass,AutoExposurePass,DecalPass,AtmospherePass,GpuCullPass,HiZBuildPass,StaticDrawCalls,TotalSubmeshInst,FrustumCulled,HiZOccluded,VisibleSubmeshInst,Pass2Rescued,SSRTraceBudget\n";
        } else if (profileStep12a || profileStep12b || profileStep13a) {
            bench6aOut << ",SsgiPass,TaaPass,MotionBlurPass,AutoExposurePass,DecalPass,AtmospherePass,GpuCullPass,StaticDrawCalls,TotalSubmeshInst,VisibleSubmeshInst\n";
        } else if (profileStep11a || profileStep11b) {
            bench6aOut << ",SsgiPass,TaaPass,MotionBlurPass,AutoExposurePass,DecalPass,AtmospherePass\n";
        } else if (profileStep10b) {
            bench6aOut << ",SsgiPass,TaaPass,MotionBlurPass,AutoExposurePass,DecalPass\n";
        } else if (profileStep10a) {
            bench6aOut << ",SsgiPass,TaaPass,MotionBlurPass,AutoExposurePass\n";
        } else if (profileStep9b) {
            bench6aOut << ",SsgiPass,TaaPass\n";
        } else if (profileStep9a) {
            bench6aOut << ",SsgiPass\n";
        } else {
            bench6aOut << "\n";
        }
    }

    int step13aWetMode = 0; // 0 = off, 1 = wet_fresh, 2 = wet_drying, 3 = wet_view
    float step13aWetClock = 0.0F;
    bool step13aEbbTriggered = false;

    int step13bFreezeDemo = 0; // > 0: freeze cull at low angle, then pull back to inspect culled pockets
    int step13bFreezeFrame = 0;

    auto applyLevelAtmosphere = [&](LevelId id) {
        if (id == LevelId::FungiOldDam) {
            renderSettings.shadows.elevation = 9.5F;
            renderSettings.shadows.azimuth = 242.0F;
            renderSettings.water.highGroundSpring = true;
            renderSettings.volumetric.overrideEnvDensity = true;
            renderSettings.volumetric.manualDensity = 0.12F;
        } else {
            renderSettings.shadows.elevation = 42.0F;
            renderSettings.shadows.azimuth = 32.0F;
            renderSettings.water.highGroundSpring = false;
            renderSettings.volumetric.overrideEnvDensity = false;
        }
    };
    auto switchLevel = [&](LevelId id) {
        game.SetLevel(id);
        deployment.Cancel();
        cinematic.Stop(camera);
        party.Reset();
        showFields = false;
        input.leftClick.reset();
        camera.SetBounds(game.Grid().Min(), game.Grid().Max());
        camera.ReturnToOverview();
        camera.Update(1.0F);
        renderer.RebuildForLevel(game);
        applyLevelAtmosphere(id);
        notice = (id == LevelId::FungiOldDam) ? "Level 2: Fungi Old Dam (F2)" : "Level 1: Classic Arena (F2)";
        noticeTime = 2.6F;
    };

    if (!initPreset.empty()) {
        const auto& p = initPreset;
        if (fungiDemo) {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
            switchLevel(LevelId::FungiOldDam);
            // Valid placements across all 3 elevation tiers (Tier 3 Y=2.20, Tier 1 Y=0.75/0.00, Tier 2 Y=1.50/0.90)
            game.PlaceTower({{1, 2}, TowerPreset::Fan, Facing::South});
            game.PlaceTower({{5, 0}, TowerPreset::Fan, Facing::South});
            game.PlaceTower({{6, 4}, TowerPreset::Push, Facing::West});
            game.PlaceTower({{12, 2}, TowerPreset::Fan, Facing::South});
            game.PlaceTower({{12, 3}, TowerPreset::Slow, Facing::West});
            game.PlaceBox({5, 1});
            game.ForceEnvironment(EnvironmentState::Normal, TideDirection::Rising);
            game.StartWave();
            const int prepSteps = (p == "step19_portal_oblique_on" || p == "step19_portal_oblique_off" ||
                                   p == "step19_portal_b_east") ? 72 : 90;
            for (int step = 0; step < prepSteps; ++step) game.Update(0.08F);
            if (p == "step18_overview" || p == "step19_overview" || p == "step19_routes_v" ||
                p == "step19_emissive_debug") {
                renderSettings.dof.enabled = false;
                if (p == "step19_routes_v") showFields = true;
                if (p == "step19_emissive_debug") renderSettings.gbufferView = 6; // G-Buffer RT2 Emissive view!
                camera.ReturnToOverview();
                camera.Zoom(0.10F);
                camera.Update(1.0F);
            } else if (p == "step19_portal_oblique_on" || p == "step19_portal_oblique_off") {
                renderSettings.dof.enabled = false;
                renderSettings.portal.mode = PortalRenderMode::TruePerspective;
                renderSettings.portal.obliqueClip = (p == "step19_portal_oblique_on");
                renderSettings.portal.resolution = 512;
                game.TogglePause();
                // Position camera cleanly on the Tier-3 high dam (~2.15 m south of Cyan Portal A {3,3}),
                // unobstructed by enemy HUD bars, looking straight through into the glowing emerald/coral valley!
                camera.SetCinematicPose({-4.55F, 2.52F, 1.65F}, {-4.50F, 2.16F, -0.50F}, 0.0F);
            } else if (p == "step19_portal_b_east") {
                renderSettings.dof.enabled = false;
                renderSettings.portal.mode = PortalRenderMode::TruePerspective;
                renderSettings.portal.obliqueClip = true;
                renderSettings.portal.resolution = 512;
                game.TogglePause();
                // Position camera inside the open valley EAST of the thin dam wall {8,4},
                // looking directly East into Violet Portal B {10,4} (+2.5, 0.56, +0.5) -> Tier-2 East Terrace!
                camera.SetCinematicPose({1.06F, 0.96F, 0.62F}, {2.50F, 0.56F, 0.50F}, 0.0F);
            } else if (p == "step18_jelly_closeup") {
                renderSettings.dof.enabled = false;
                camera.SetCinematicPose({-2.35F, 1.85F, 2.35F}, {-0.55F, 0.72F, -0.45F}, 0.0F);
            } else if (p == "step18_glass_closeup") {
                renderSettings.dof.enabled = true;
                renderSettings.dof.mode = DofMode::Manual;
                renderSettings.dof.manualFocusDistance = 3.25F;
                renderSettings.dof.aperture = 0.85F;
                camera.SetCinematicPose({-3.25F, 2.45F, -2.10F}, {-0.55F, 1.05F, -0.50F}, 1.0F);
            } else if (p == "step18_thin_wall_vxgi") {
                renderSettings.dof.enabled = false;
                renderSettings.vxgi.filter = VxgiFilter::Directional;
                camera.SetCinematicPose({0.65F, 3.65F, 4.15F}, {0.45F, 0.55F, -0.55F}, 0.0F);
            } else if (p == "step20a_giant_ssss_on" || p == "step20a_giant_ssss_off" ||
                       p == "step20a_sss_mask" || p == "step20a_sss_delta" ||
                       p == "step20a_emissive_rt2") {
                renderSettings.dof.enabled = false;
                renderSettings.autoExposure.enabled = false;
                renderSettings.exposure = 1.05F;
                renderSettings.shadows.elevation = 22.0F;
                renderSettings.shadows.azimuth = 248.0F;
                renderSettings.ssss.enabled = (p != "step20a_giant_ssss_off");
                renderSettings.ssss.debugView = (p == "step20a_sss_mask") ? 1
                                              : (p == "step20a_sss_delta") ? 2 : 0;
                if (p == "step20a_emissive_rt2") {
                    renderSettings.gbufferView = 6;
                }
                game.TogglePause();
                // Side-lit 3/4 view framing the centerpiece giant warm-orange jelly umbrella {7,3} (-0.54, 1.85, -0.50)
                // so the golden-sunlit left flank, razor-sharp wet specular, and deep shadow terminator bisect the cap,
                // while active skinned monsters march right beside it in the sunlit valley!
                camera.SetCinematicPose({-1.15F, 3.05F, 3.15F}, {-1.05F, 1.18F, -0.35F}, 0.0F);
                if (f1Demo == "debug_csm") renderDebug.SelectDebugViewByIndex(renderSettings, 8);
                else if (f1Demo == "debug_tile") renderDebug.SelectDebugViewByIndex(renderSettings, 12);
                else if (f1Demo == "debug_gi") renderDebug.SelectDebugViewByIndex(renderSettings, 14);
                else if (f1Demo == "debug_wet") renderDebug.SelectDebugViewByIndex(renderSettings, 20);
                else if (f1Demo == "debug_vel") renderDebug.SelectDebugViewByIndex(renderSettings, 25);
                else if (f1Demo == "debug_cycle_restore") {
                    // Exercise strict mutual-exclusion transitions in sequence then restore Final Lit!
                    for (const int viewIdx : {8, 12, 20, 14, 25, 15, 0}) {
                        renderDebug.SelectDebugViewByIndex(renderSettings, viewIdx);
                    }
                }
            } else if (p == "step18_f9_tour" || p == "step19_f9_tour") {
                cinematic.Toggle(camera);
            }
        } else if (vfxDemo) {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
            renderSettings.dof.enabled = initPreset == "step15_cinema";
            buildVfxScene();
            if (initPreset == "step15_cinema") cinematic.Toggle(camera);
        } else if (ltcDemo) {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
            renderSettings.dof.enabled = false;
            renderSettings.ltc.demo = p != "step14c_only";
            renderSettings.ltc.viewOnly = p == "step14c_only" || p == "step14c_calibration";
            renderSettings.pbr.calibration = p == "step14c_calibration";
            game.PlaceTower({{6, 3}, TowerPreset::Fan, Facing::South});
            game.PlaceTower({{7, 2}, TowerPreset::Line, Facing::South});
            game.ForceEnvironment(p == "step14c_tide" ? EnvironmentState::Tide : EnvironmentState::Normal);
            game.StartWave();
            for (int step = 0; step < 44; ++step) game.Update(0.08F);
            if (p == "step14c_tide") game.PlacePad({8, 4});
            game.TogglePause();
            camera.FocusOn(glm::vec3{-0.7F, 0.5F, 0.40F});
            camera.Update(1.0F);
            camera.Orbit(0.0F, -58.0F);
            camera.Zoom(0.32F);
        } else if (p == "step14b_clouds" || p == "step14b_sunset" || p == "step14b_shadow") {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
            renderSettings.shadows.azimuth = 270.0F;
            renderSettings.shadows.elevation = p == "step14b_sunset" ? 8.0F : 55.0F;
            renderSettings.clouds.viewShadow = p == "step14b_shadow";
            game.ForceEnvironment(EnvironmentState::Normal);
            game.StartWave();
            if (p != "step14b_shadow") {
                game.TogglePause();
                camera.FocusOn(glm::vec3{0.0F, 2.8F, 0.0F});
                camera.Update(1.0F);
                camera.Orbit(0.0F, -120.0F);
                camera.Zoom(-0.35F);
            }
        } else if (thinWallDemo) {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
            auto& vxgi = renderSettings.vxgi;
            vxgi.thinWallExperiment = true;
            vxgi.specular = 0.0F;
            vxgi.viewOnly = true;
            char mode[16]{};
            GetEnvironmentVariableA("TD_STEP16B_FILTER", mode, sizeof(mode));
            vxgi.filter = std::string(mode) == "iso" ? VxgiFilter::Isotropic : VxgiFilter::Directional;
            GetEnvironmentVariableA("TD_STEP16B_SOURCE", mode, sizeof(mode));
            vxgi.experimentSource = mode[0] != '0';
            GetEnvironmentVariableA("TD_STEP16B_VIEW", mode, sizeof(mode));
            vxgi.viewOnly = std::string(mode) != "context";
            renderSettings.shadows.enabled = false;
            renderSettings.lights.enabled = false;
            renderSettings.dof.enabled = false;
            renderSettings.ssr.opaqueEnabled = false;
            renderSettings.autoExposure.enabled = false;
            renderSettings.exposure = 1.0F;
            renderSettings.aaMode = AaMode::Off;
            renderSettings.pbr.sunIntensity = vxgi.viewOnly ? 0.0F : 1.0F;
            game.StartWave();
            game.TogglePause();
            const bool offscreen = initPreset == "step16b_offscreen";
            camera.SetCinematicPose({-0.6875F, offscreen ? 2.2F : 4.3F, -1.71F},
                                    {offscreen ? -0.6875F : -1.30F, 0.0F, -1.50F}, 0.0F);
            if (captureThinWall) {
                std::filesystem::create_directories(thinWallDir);
                glfwSetWindowSize(window, 640, 1280);
            }
        } else if (vxgiDemo) {
            renderSettings.vxgi.filter = VxgiFilter::Isotropic;
            if (p == "step14a_offscreen") {
                game.PlaceTower({{6, 3}, TowerPreset::Fan, Facing::East});
            }
            game.ForceEnvironment(EnvironmentState::Darkness);
            game.StartWave();
            game.TogglePause();
            renderSettings.shadows.enabled = false;
            renderSettings.lights.enabled = false;
            renderSettings.dof.enabled = false;
            renderSettings.autoExposure.enabled = false;
            camera.FocusOn(glm::vec3{1.42F, 0.4F, 0.7F});
            camera.Update(1.0F);
            camera.Zoom(0.80F);
        } else if (p == "step13b_low_occ_on" || p == "step13b_low_occ_frozen" ||
            p == "step13b_ssr_hiz" || p == "step13b_ssr_7a" ||
            p == "step13b_ssr_only_hiz" || p == "step13b_ssr_only_7a") {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
            renderSettings.dof.enabled = false;
            if (p == "step13b_low_occ_on" || p == "step13b_low_occ_frozen") {
                renderSettings.gpuDriven.enabled = true;
                renderSettings.gpuDriven.frustumCulling = true;
                renderSettings.gpuDriven.occlusionCulling = true;
                renderSettings.gpuDriven.stressInstances = 2048;
                game.ForceEnvironment(EnvironmentState::Normal, TideDirection::Rising);
                game.StartWave();
                for (int step = 0; step < 20; ++step) game.Update(0.1F);
                game.TogglePause();
                // Position camera low right behind high-ground blocks so peripheral pillars behind them are Hi-Z occluded!
                camera.FocusOn(glm::vec3{-1.5F, -0.65F, 0.8F});
                camera.Update(1.0F);
                camera.Orbit(18.0F, -108.0F);
                camera.Zoom(0.75F);
                camera.Update(1.0F);
                if (p == "step13b_low_occ_frozen") {
                    step13bFreezeDemo = 1;
                }
            } else {
                // Wet tide-ebb close-up comparing SSR 7A Exponential vs SSR 13B Hi-Z!
                renderSettings.ssr.traceMode = (p == "step13b_ssr_7a" || p == "step13b_ssr_only_7a")
                    ? SsrTraceMode::Exponential7A : SsrTraceMode::HiZ13B;
                renderSettings.ssr.viewOnly = (p == "step13b_ssr_only_hiz" || p == "step13b_ssr_only_7a");
                step13aWetMode = 1;
                game.ForceEnvironment(EnvironmentState::Tide, TideDirection::Rising);
                game.StartWave();
                for (int step = 0; step < 260; ++step) game.Update(0.1F);
                const std::array<std::pair<TowerPreset, Facing>, 4> wanted{{
                    {TowerPreset::Line, Facing::South},
                    {TowerPreset::Fan, Facing::South},
                    {TowerPreset::Push, Facing::East},
                    {TowerPreset::Pull, Facing::West},
                }};
                std::size_t placed = 0;
                for (int z = 1; z < grid.CellsZ() - 1 && placed < wanted.size(); ++z) {
                    for (int x = 3; x < grid.CellsX() - 2 && placed < wanted.size(); x += 2) {
                        const TileCoord cell{x, z};
                        if (game.CheckPlacement(cell, wanted[placed].first) == Game::Placement::Allowed) {
                            game.PlaceTower({cell, wanted[placed].first, wanted[placed].second});
                            ++placed;
                        }
                    }
                }
                camera.FocusOn(glm::vec3{-0.5F, 0.25F, 0.8F});
                camera.Update(1.0F);
                camera.Orbit(0.0F, -58.0F);
                camera.Update(1.0F);
            }
        } else if (p == "step13a_terrain_pbr" || p == "step13a_terrain_off" ||
            p == "step13a_wet_fresh" || p == "step13a_wet_drying" || p == "step13a_wet_view") {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
            renderSettings.dof.enabled = false;
            renderSettings.terrain.enabled = (p != "step13a_terrain_off");
            renderSettings.terrain.dynamicWetness = true;
            renderSettings.terrain.viewWetness = (p == "step13a_wet_view");
            if (p == "step13a_wet_fresh") step13aWetMode = 1;
            else if (p == "step13a_wet_drying") step13aWetMode = 2;
            else if (p == "step13a_wet_view") step13aWetMode = 3;
            game.ForceEnvironment(step13aWetMode > 0 ? EnvironmentState::Tide : EnvironmentState::Normal,
                                  TideDirection::Rising);
            game.StartWave();
            // Advance enough for 2-3 towers without letting Resonance blanket the whole board in Normal mode.
            const int prepSteps = (step13aWetMode > 0) ? 260 : 12;
            for (int step = 0; step < prepSteps; ++step) {
                game.Update(0.1F);
            }
            // Place a balanced set of towers affordable at current cost for crisp close-up framing.
            const std::array<std::pair<TowerPreset, Facing>, 4> wanted{{
                {TowerPreset::Line, Facing::South},
                {TowerPreset::Fan, Facing::South},
                {TowerPreset::Push, Facing::East},
                {TowerPreset::Pull, Facing::West},
            }};
            std::size_t placed = 0;
            for (int z = 1; z < grid.CellsZ() - 1 && placed < wanted.size(); ++z) {
                for (int x = 3; x < grid.CellsX() - 2 && placed < wanted.size(); x += 2) {
                    const TileCoord cell{x, z};
                    if (game.CheckPlacement(cell, wanted[placed].first) == Game::Placement::Allowed) {
                        game.PlaceTower({cell, wanted[placed].first, wanted[placed].second});
                        ++placed;
                    }
                }
            }
            if (step13aWetMode == 0) {
                game.TogglePause();
                camera.FocusOn(glm::vec3{-0.5F, 0.25F, 0.8F});
                camera.Update(1.0F);
                camera.Orbit(0.0F, -45.0F);
                camera.Update(1.0F);
            } else {
                // Lower camera angle to highlight wet road SSR reflections of towers, pillars, and sky!
                camera.FocusOn(glm::vec3{-0.5F, 0.25F, 0.8F});
                camera.Update(1.0F);
                camera.Orbit(0.0F, -55.0F);
                camera.Update(1.0F);
            }
        } else if (p == "legacy") {
            ApplyQualityPreset(renderSettings, QualityPreset::Legacy);
        } else if (p == "high") {
            ApplyQualityPreset(renderSettings, QualityPreset::HighPerformance);
        } else if (p == "ultra") {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
        } else if (p == "fxaa_edges") {
            ApplyQualityPreset(renderSettings, QualityPreset::HighPerformance);
            renderSettings.aaMode = AaMode::Fxaa;
            renderSettings.fxaa.enabled = true;
            renderSettings.fxaa.showEdges = true;
        } else if (p == "fxaa_off") {
            ApplyQualityPreset(renderSettings, QualityPreset::HighPerformance);
            renderSettings.aaMode = AaMode::Off;
            renderSettings.fxaa.enabled = false;
        } else if (p == "taa_vel" || p == "taa_on" || p == "taa_fxaa" || p == "taa_off") {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
            if (p == "taa_fxaa") {
                renderSettings.aaMode = AaMode::Fxaa;
                renderSettings.fxaa.enabled = true;
            } else if (p == "taa_off") {
                renderSettings.aaMode = AaMode::Off;
                renderSettings.fxaa.enabled = false;
            } else {
                renderSettings.aaMode = AaMode::Taa;
                renderSettings.taa.viewVelocity = (p == "taa_vel");
            }
            game.ForceEnvironment(EnvironmentState::Normal, TideDirection::Rising);
            game.StartWave();
            for (int step = 0; step < 50; ++step) {
                game.Update(0.08F);
            }
        } else if (p == "step12b_closeup_mdi" || p == "step12b_closeup_cpu" ||
                   p == "step12b_normal" || p == "step12b_metallic" ||
                   p == "step12b_roughness" || p == "step12b_emissive" ||
                   p == "step12b_stress_2048") {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
            renderSettings.gpuDriven.enabled = (p != "step12b_closeup_cpu");
            renderSettings.gpuDriven.frustumCulling = true;
            renderSettings.gpuDriven.stressInstances = (p == "step12b_stress_2048") ? 2048 : 0;
            renderSettings.dof.enabled = false; // Keep all close-up PBR micro-textures razor sharp
            if (p == "step12b_normal") renderSettings.pbr.debugView = 2;
            else if (p == "step12b_metallic") renderSettings.pbr.debugView = 3;
            else if (p == "step12b_roughness") renderSettings.pbr.debugView = 4;
            else if (p == "step12b_emissive") renderSettings.pbr.debugView = 6;
            game.ForceEnvironment(EnvironmentState::Normal, TideDirection::Rising);
            game.StartWave();
            for (int step = 0; step < 300; ++step) {
                game.Update(0.1F);
            }
            const std::array<std::pair<TowerPreset, Facing>, 4> wanted{{
                {TowerPreset::Line, Facing::South},
                {TowerPreset::Fan, Facing::South},
                {TowerPreset::Push, Facing::South},
                {TowerPreset::Pull, Facing::South},
            }};
            glm::vec3 focusTarget{0.0F, 0.35F, 0.0F};
            std::size_t placed = 0;
            for (int z = 1; z < grid.CellsZ() - 1 && placed < wanted.size(); ++z) {
                for (int x = 3; x < grid.CellsX() - 2 && placed < wanted.size(); ++x) {
                    const TileCoord cell{x, z};
                    if (game.CheckPlacement(cell, wanted[placed].first) == Game::Placement::Allowed) {
                        game.PlaceTower({cell, wanted[placed].first, wanted[placed].second});
                        if (placed == 1) {
                            focusTarget = game.TowerBase(cell) + glm::vec3{0.0F, 0.35F, 0.0F};
                        }
                        ++placed;
                    }
                }
            }
            // Place a route box and a float pad if valid tiles exist so all 8 assets appear.
            bool boxPlaced = false;
            bool padPlaced = false;
            for (int z = 1; z < grid.CellsZ() - 1 && (!boxPlaced || !padPlaced); ++z) {
                for (int x = 2; x < grid.CellsX() - 2 && (!boxPlaced || !padPlaced); ++x) {
                    const TileCoord cell{x, z};
                    if (!boxPlaced && game.CheckBoxPlacement(cell) == Game::Placement::Allowed) {
                        game.PlaceBox(cell);
                        boxPlaced = true;
                    }
                    if (!padPlaced && game.CheckPadPlacement(cell) == Game::Placement::Allowed) {
                        game.PlacePad(cell);
                        padPlaced = true;
                    }
                }
            }
            game.TogglePause();
            if (p == "step12b_stress_2048") {
                camera.Zoom(-0.85F);
                camera.Update(1.0F);
            } else {
                camera.FocusOn(focusTarget);
                camera.Update(1.0F);
                camera.Zoom(0.35F);
                camera.Update(1.0F);
            }
        } else if (p == "mdi_on" || p == "mdi_cpu" || p == "mdi_stress" || p == "mdi_freeze_cull") {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
            renderSettings.gpuDriven.enabled = (p != "mdi_cpu");
            renderSettings.gpuDriven.frustumCulling = true;
            renderSettings.gpuDriven.stressInstances = (p == "mdi_stress" || p == "mdi_freeze_cull") ? 2048 : 0;
            game.ForceEnvironment(EnvironmentState::Normal, TideDirection::Rising);
            game.StartWave();
            for (int step = 0; step < 50; ++step) {
                game.Update(0.1F);
            }
            const std::array<std::pair<TowerPreset, Facing>, 4> wanted{{
                {TowerPreset::Line, Facing::East},
                {TowerPreset::Fan, Facing::South},
                {TowerPreset::Push, Facing::West},
                {TowerPreset::Pull, Facing::North},
            }};
            std::size_t placed = 0;
            for (int z = 1; z < grid.CellsZ() - 1 && placed < wanted.size(); ++z) {
                for (int x = 2; x < grid.CellsX() - 2 && placed < wanted.size(); x += 3) {
                    const TileCoord cell{x, z};
                    if (game.CheckPlacement(cell, wanted[placed].first) == Game::Placement::Allowed) {
                        game.PlaceTower({cell, wanted[placed].first, wanted[placed].second});
                        ++placed;
                    }
                }
            }
            game.TogglePause();
            if (p == "mdi_stress") {
                camera.Zoom(-0.85F);
                camera.Update(1.0F);
            } else if (p == "mdi_freeze_cull") {
                camera.FocusOn(glm::vec3{-2.0F, 0.3F, 0.5F});
                camera.Update(1.0F);
            }
        } else if (p == "froxel_normal" || p == "froxel_dark" || p == "froxel_dark_7b" ||
                   p == "froxel_dark_only" || p == "froxel_storm_godrays" || p == "froxel_freeze") {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
            renderSettings.volumetric.mode = (p == "froxel_dark_7b") ? VolumetricMode::ScreenSpace7B : VolumetricMode::Froxel3D;
            renderSettings.volumetric.enabled = true;
            renderSettings.volumetric.viewOnly = (p == "froxel_dark_only");
            if (p == "froxel_normal") {
                game.ForceEnvironment(EnvironmentState::Normal, TideDirection::Rising);
            } else if (p == "froxel_freeze") {
                game.ForceEnvironment(EnvironmentState::Freeze, TideDirection::Rising);
            } else if (p == "froxel_storm_godrays") {
                game.ForceEnvironment(EnvironmentState::OriginiumStorm, TideDirection::Rising);
                renderSettings.shadows.azimuth = -90.0F;
                renderSettings.shadows.elevation = 14.0F;
                camera.Orbit(0.0F, -90.0F);
                camera.Update(1.0F);
            } else {
                game.ForceEnvironment(EnvironmentState::Darkness, TideDirection::Rising);
                game.StartWave();
                for (int step = 0; step < 80; ++step) {
                    game.Update(0.1F);
                }
                const std::array<std::pair<TowerPreset, Facing>, 4> wanted{{
                    {TowerPreset::Line, Facing::East},
                    {TowerPreset::Line, Facing::South},
                    {TowerPreset::Line, Facing::West},
                    {TowerPreset::Line, Facing::North},
                }};
                std::size_t placed = 0;
                for (int z = 1; z < grid.CellsZ() - 1 && placed < wanted.size(); ++z) {
                    for (int x = 2; x < grid.CellsX() - 2 && placed < wanted.size(); x += 3) {
                        const TileCoord cell{x, z};
                        if (game.CheckPlacement(cell, wanted[placed].first) == Game::Placement::Allowed) {
                            game.PlaceTower({cell, wanted[placed].first, wanted[placed].second});
                            ++placed;
                        }
                    }
                }
                game.TogglePause();
            }
        } else if (p == "atmo_noon" || p == "atmo_sunset" || p == "atmo_twilight" || p == "atmo_storm" || p == "atmo_legacy") {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
            renderSettings.shadows.azimuth = -90.0F; // Place sun directly behind the map toward the horizon
            if (p == "atmo_noon") {
                renderSettings.shadows.elevation = 58.0F;
                game.ForceEnvironment(EnvironmentState::Normal, TideDirection::Rising);
            } else if (p == "atmo_sunset") {
                renderSettings.shadows.elevation = 8.0F;
                game.ForceEnvironment(EnvironmentState::Normal, TideDirection::Rising);
            } else if (p == "atmo_twilight") {
                renderSettings.shadows.elevation = -2.0F;
                game.ForceEnvironment(EnvironmentState::Normal, TideDirection::Rising);
            } else if (p == "atmo_storm") {
                renderSettings.shadows.elevation = 24.0F;
                game.ForceEnvironment(EnvironmentState::OriginiumStorm, TideDirection::Rising);
            } else {
                renderSettings.shadows.elevation = 8.0F;
                renderSettings.atmosphere.mode = SkyMode::LegacyHdri;
                renderSettings.atmosphere.dynamicIbl = false;
                game.ForceEnvironment(EnvironmentState::Normal, TideDirection::Rising);
            }
            // Tilt camera lower so the horizon & sun disk are clearly visible above the map!
            camera.Orbit(0.0F, -110.0F);
            camera.Update(1.0F);
        } else if (p == "contact_on" || p == "contact_off" || p == "contact_only") {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
            renderSettings.contactShadows.enabled = (p != "contact_off");
            renderSettings.contactShadows.viewOnly = (p == "contact_only");
            game.ForceEnvironment(EnvironmentState::Normal, TideDirection::Rising);
            game.StartWave();
            for (int step = 0; step < 65; ++step) {
                game.Update(0.08F);
            }
            game.TogglePause();
            camera.FocusOn(glm::vec3{-2.5F, 0.35F, 0.5F});
            camera.Update(1.0F);
        } else if (p == "decal_res" || p == "decal_frost" || p == "decal_bounds") {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
            renderSettings.decals.showBounds = (p == "decal_bounds");
            if (p == "decal_frost") {
                game.ForceEnvironment(EnvironmentState::Freeze, TideDirection::Rising);
            } else {
                game.ForceEnvironment(EnvironmentState::Normal, TideDirection::Rising);
            }
            camera.FocusOn(glm::vec3{-3.0F, 0.30F, 1.0F});
            camera.Update(1.0F);
        } else if (p == "mb_tile" || p == "mb_on" || p == "mb_off") {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
            renderSettings.motionBlur.enabled = (p != "mb_off");
            renderSettings.motionBlur.viewTileVelocity = (p == "mb_tile");
            game.StartWave();
            for (int step = 0; step < 65; ++step) {
                game.Update(0.08F);
            }
        } else if (p == "lut_normal" || p == "lut_tide" || p == "lut_dark" || p == "lut_freeze" || p == "lut_storm" || p == "lut_off") {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
            renderSettings.colorGrading.lutEnabled = (p != "lut_off");
            if (p == "lut_tide") {
                game.ForceEnvironment(EnvironmentState::Tide, TideDirection::Rising);
            } else if (p == "lut_dark") {
                game.ForceEnvironment(EnvironmentState::Darkness, TideDirection::Rising);
            } else if (p == "lut_freeze") {
                game.ForceEnvironment(EnvironmentState::Freeze, TideDirection::Rising);
            } else if (p == "lut_storm") {
                game.ForceEnvironment(EnvironmentState::OriginiumStorm, TideDirection::Rising);
            } else {
                game.ForceEnvironment(EnvironmentState::Normal, TideDirection::Rising);
            }
        } else if (p == "soft_on" || p == "soft_off") {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
            renderSettings.particles.softParticles = (p == "soft_on");
            game.ForceEnvironment(EnvironmentState::OriginiumStorm, TideDirection::Rising);
            camera.FocusOn(glm::vec3{0.0F, 0.3F, 0.0F});
            camera.Update(1.0F);
        } else if (p == "ssr_only") {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
            renderSettings.ssr.viewOnly = true;
        } else if (p == "dark_vol" || p == "vol_only") {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
            renderSettings.volumetric.viewOnly = (p == "vol_only");
            game.ForceEnvironment(EnvironmentState::Darkness, TideDirection::Rising);
            // Place valid directional towers (E/S/W/N) using public Game API for visual verification.
            game.StartWave();
            for (int step = 0; step < 300; ++step) {
                game.Update(0.1F);
            }
            const std::array<std::pair<TowerPreset, Facing>, 4> wanted{{
                {TowerPreset::Line, Facing::East},
                {TowerPreset::Fan, Facing::South},
                {TowerPreset::Push, Facing::West},
                {TowerPreset::Pull, Facing::North},
            }};
            std::size_t placed = 0;
            for (int z = 1; z < grid.CellsZ() - 1 && placed < wanted.size(); ++z) {
                for (int x = 2; x < grid.CellsX() - 2 && placed < wanted.size(); x += 3) {
                    const TileCoord cell{x, z};
                    if (game.CheckPlacement(cell, wanted[placed].first) == Game::Placement::Allowed) {
                        game.PlaceTower({cell, wanted[placed].first, wanted[placed].second});
                        ++placed;
                    }
                }
            }
            game.TogglePause();
        } else if (p == "swe_spring" || p == "swe_wireframe" || p == "swe_velocity") {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
            renderSettings.water.mode = WaterMode::ShallowWaterTess;
            renderSettings.water.highGroundSpring = true;
            renderSettings.wireframe = (p == "swe_wireframe");
            renderSettings.water.fluidDebugView = (p == "swe_velocity") ? 2 : 0;
        } else if (p == "dark_spot_shadow" || p == "focus_dof" || p == "tilt_shift" || p == "dof_coc") {
            ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
            if (p == "dark_spot_shadow") {
                game.ForceEnvironment(EnvironmentState::Darkness, TideDirection::Rising);
            }
            if (p == "tilt_shift") {
                renderSettings.dof.mode = DofMode::TiltShiftOverview;
            } else if (p == "dof_coc") {
                renderSettings.dof.viewCoC = true;
            }
            game.StartWave();
            for (int step = 0; step < 65; ++step) {
                game.Update(0.1F);
            }
            const std::array<std::pair<TowerPreset, Facing>, 4> wanted{{
                {TowerPreset::Line, Facing::East},
                {TowerPreset::Line, Facing::South},
                {TowerPreset::Line, Facing::West},
                {TowerPreset::Line, Facing::North},
            }};
            std::size_t placed = 0;
            TileCoord firstTowerCell{0, 0};
            for (int z = 1; z < grid.CellsZ() - 1 && placed < wanted.size(); ++z) {
                for (int x = 2; x < grid.CellsX() - 2 && placed < wanted.size(); x += 3) {
                    const TileCoord cell{x, z};
                    if (game.CheckPlacement(cell, wanted[placed].first) == Game::Placement::Allowed) {
                        game.PlaceTower({cell, wanted[placed].first, wanted[placed].second});
                        if (placed == 0) {
                            firstTowerCell = cell;
                        }
                        ++placed;
                    }
                }
            }
            if ((p == "focus_dof" || p == "dof_coc") && placed > 0) {
                camera.FocusOn(game.TowerBase(firstTowerCell) + glm::vec3{0.0F, 0.42F, 0.0F});
                camera.Update(1.0F);
            }
        }
    }

    std::string benchCsvPath;
    char benchEnv[1024]{};
    if (const DWORD len = GetEnvironmentVariableA("TD_STEP5B_BENCH", benchEnv, sizeof(benchEnv));
        len > 0 && len < sizeof(benchEnv)) {
        benchCsvPath.assign(benchEnv, len);
        glfwSetWindowSize(window, 1280, 880);
        renderSettings.path = RenderPath::DeferredPbr;
        renderSettings.deferredMode = DeferredMode::Tiled;
        renderSettings.aces = true;
        renderSettings.bloom.enabled = true;
        renderSettings.ssao.enabled = true;
    }
    struct BenchCase {
        const char* label;
        EnvironmentState env;
        WaterMode waterMode;
        bool viewDepth;
        ParticleMode particleMode;
        int particleCount;
        bool showWind;
    };
    const std::array<BenchCase, 6> benchCases{{
        {"Tide Depth Water", EnvironmentState::Tide, WaterMode::DepthShader, false, ParticleMode::GpuCompute, 3072, false},
        {"Tide Legacy Water", EnvironmentState::Tide, WaterMode::Legacy, false, ParticleMode::GpuCompute, 3072, false},
        {"Storm GPU Compute 3072", EnvironmentState::OriginiumStorm, WaterMode::DepthShader, false, ParticleMode::GpuCompute, 3072, true},
        {"Storm CPU Legacy 3072", EnvironmentState::OriginiumStorm, WaterMode::DepthShader, false, ParticleMode::CpuLegacy, 3072, false},
        {"Storm GPU Compute 65536", EnvironmentState::OriginiumStorm, WaterMode::DepthShader, false, ParticleMode::GpuCompute, 65536, false},
        {"Storm CPU Legacy 65536", EnvironmentState::OriginiumStorm, WaterMode::DepthShader, false, ParticleMode::CpuLegacy, 65536, false},
    }};
    std::size_t benchIndex = 0;
    int benchFrame = 0;
    bool benchConfigured = false;
    std::vector<double> benchWater, benchPComp, benchPDraw, benchGpuTotal, benchCpuFrame;
    std::ofstream benchOut;
    if (!benchCsvPath.empty()) {
        benchOut.open(benchCsvPath);
        benchOut << "Scenario,ParticleMode,Particles,Water_ms,ParticleCompute_ms,ParticleDraw_ms,TotalGPU_ms,Frame_ms,FPS\n";
    }

    while (glfwWindowShouldClose(window) == GLFW_FALSE) {
        glfwPollEvents();
        const double now = glfwGetTime();
        const double realDeltaSeconds = now - previousTime;
        const float deltaSeconds = std::min(static_cast<float>(realDeltaSeconds), 0.05F);
        previousTime = now;
        int framebufferWidth = 0, framebufferHeight = 0;
        int windowWidth = 0, windowHeight = 0;
        glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);
        glfwGetWindowSize(window, &windowWidth, &windowHeight);
        if (framebufferWidth <= 0 || framebufferHeight <= 0 || windowWidth <= 0 || windowHeight <= 0 ||
            glfwGetWindowAttrib(window, GLFW_ICONIFIED)) {
            party.Update(realDeltaSeconds, game.IsPaused());
            input.ClearMouse();
            glfwWaitEventsTimeout(0.1);
            continue;
        }
        const bool debugToggled = JustPressed(KeyDown(window, GLFW_KEY_F1), input.debugDown);
        if (debugToggled) {
            renderDebug.Toggle();
        }
        // Discard accumulated GLFW events if either ImGui frame owned the gesture.
        const bool previousMouseCapture = renderDebug.CapturesMouse();
        const bool previousKeyboardCapture = renderDebug.CapturesKeyboard();
        renderDebug.BeginFrame();
        const bool mouseCaptured = debugToggled || previousMouseCapture || renderDebug.CapturesMouse();
        input.keyboardCaptured = mouseCaptured || previousKeyboardCapture || renderDebug.CapturesKeyboard();
        if (mouseCaptured) {
            input.ClearMouse();
        }
        const bool wasInspecting = deployment.InspectedCell() || deployment.InspectedEnemy();
        std::optional<LevelId> requestedLevel;
        if (GamePressed(input, KeyDown(window, GLFW_KEY_F2), input.levelDown)) {
            requestedLevel = game.CurrentLevel() == LevelId::Classic ? LevelId::FungiOldDam : LevelId::Classic;
        }
        const bool toggleCinematic = GamePressed(input, KeyDown(window, GLFW_KEY_F9), input.cinematicDown);
        if (std::exchange(cinematicControls.toggleRequested, false) || toggleCinematic) cinematic.Toggle(camera);
        if (GamePressed(input, KeyDown(window, GLFW_KEY_ESCAPE), input.escapeDown)) {
            if (!cinematic.Stop(camera) && deployment.Stage() == DeploymentStage::Idle) {
                glfwSetWindowShouldClose(window, GLFW_TRUE);
            }
            deployment.Cancel();
            input.leftClick.reset();
            noticeTime = 0.0F;
        }
        if (std::exchange(input.rightClick, false)) {
            deployment.Back();
            input.leftClick.reset();
            noticeTime = 0.0F;
        }

        camera.SetViewport(framebufferWidth, framebufferHeight);
        const bool manualCamera = input.orbitDelta != glm::vec2(0) || input.scroll != 0.0 ||
            (!input.keyboardCaptured && (KeyDown(window, GLFW_KEY_W) || KeyDown(window, GLFW_KEY_A) ||
                                         KeyDown(window, GLFW_KEY_S) || KeyDown(window, GLFW_KEY_D) ||
                                         KeyDown(window, GLFW_KEY_Q) || KeyDown(window, GLFW_KEY_E)));
        if (manualCamera) cinematic.Stop(camera);
        UpdateCamera(window, input, camera, deltaSeconds);
        if (GamePressed(input, KeyDown(window, GLFW_KEY_F), input.overviewDown)) {
            cinematic.Stop(camera);
            if (deployment.InspectedCell() || deployment.InspectedEnemy()) {
                deployment.Cancel();
            }
            camera.ReturnToOverview();
        }

        noticeTime -= deltaSeconds;
        if (GamePressed(input, KeyDown(window, GLFW_KEY_R), input.resetDown)) {
            game.Reset();
            renderer.ResetClouds();
            renderer.ResetCombatVfx();
            cinematic.Stop(camera);
            party.Reset();
            showFields = false;
            deployment.Cancel();
            input.leftClick.reset();
            camera.ReturnToOverview();
            noticeTime = 0.0F;
        }
        const bool enterPressed = GamePressed(input, KeyDown(window, GLFW_KEY_ENTER) ||
                                               KeyDown(window, GLFW_KEY_KP_ENTER), input.startDown);
        const bool spacePressed = GamePressed(input, KeyDown(window, GLFW_KEY_SPACE), input.pauseDown);
        if ((game.GetPhase() == Game::Phase::Build && (enterPressed || spacePressed)) ||
            (game.GetPhase() == Game::Phase::Intermission && enterPressed)) {
            game.StartWave();
        } else if (spacePressed && (game.GetPhase() == Game::Phase::Wave ||
                                   game.GetPhase() == Game::Phase::Intermission)) {
            game.TogglePause();
        }
        if (GamePressed(input, KeyDown(window, GLFW_KEY_F8), input.partyDown)) {
            party.Toggle(game.IsPaused());
        }
        party.Update(realDeltaSeconds, game.IsPaused());
        UpdateEnvironmentKeys(window, input, game);
        if (GamePressed(input, KeyDown(window, GLFW_KEY_V) || KeyDown(window, GLFW_KEY_TAB), input.fieldOverlayDown)) {
            showFields = !showFields;
        }
        if (GamePressed(input, KeyDown(window, GLFW_KEY_T), input.speedDown)) {
            game.ToggleSpeed();
        }
        if (GamePressed(input, KeyDown(window, GLFW_KEY_L), input.lighteningDown)) {
            game.ToggleDemoLightening();
        }
        if (step13bFreezeDemo > 0) {
            ++step13bFreezeFrame;
            if (step13bFreezeFrame == 20) {
                renderSettings.gpuDriven.freezeCullFrustum = true;
            } else if (step13bFreezeFrame == 22) {
                camera.ReturnToOverview();
                camera.Zoom(-0.75F);
                camera.Update(1.0F);
            }
        }
        if (step13aWetMode > 0 && !game.IsPaused()) {
            step13aWetClock += deltaSeconds;
            if (!step13aEbbTriggered && step13aWetClock >= 1.6F) {
                game.ForceEnvironment(EnvironmentState::Tide, TideDirection::Ebbing);
                step13aEbbTriggered = true;
            }
            const float stopTime = (step13aWetMode == 2) ? 7.2F : 3.6F;
            if (step13aWetClock >= stopTime) {
                game.TogglePause();
            }
        }
        game.Update((profileStep13b || profileStep14b || profileStep14c || profileCombat) ? 1.0F / 60.0F : deltaSeconds);
        cinematic.Update(camera, profileStep16a ? 1.0F / 60.0F : deltaSeconds, game.IsPaused(), cinematicControls,
                         game.CurrentLevel());
        deployment.ValidateInspection(game);
        if (MatchEnded(game) && (deployment.Preset() || deployment.Stage() == DeploymentStage::BoxHover ||
                                 deployment.Stage() == DeploymentStage::PadHover)) {
            deployment.Cancel();
        }

        const auto inside = [windowWidth, windowHeight](glm::vec2 point) {
            return point.x >= 0.0F && point.x < windowWidth &&
                   point.y >= 0.0F && point.y < windowHeight;
        };
        const auto rayAt = [&](glm::vec2 point) {
            return BuildRayFromScreen(camera, point.x, point.y, windowWidth, windowHeight,
                                      framebufferWidth, framebufferHeight);
        };
        const auto facingAt = [&](const TowerPlacement& locked, glm::vec2 point) {
            return FacingAtCursor(camera.Projection() * camera.View(), game.TowerBase(locked.cell),
                                  grid.TileSize(), point, windowWidth, windowHeight, locked.facing);
        };
        const auto towerTileAt = [&](glm::vec2 point) {
            const auto ray = rayAt(point);
            if (!game.Pads().empty()) {
                const auto prop = PickStructure(ray, game);
                if (prop && game.HasPad(*prop)) {
                    return prop;
                }
            }
            return PickTile(ray, grid);
        };

        const auto retreat = [&] {
            const auto stage = deployment.Stage();
            if (deployment.Retreat(game)) {
                notice = stage == DeploymentStage::InspectingRock ? "Rock removed | Routes updated" :
                    (stage == DeploymentStage::InspectingBox ? "Box retreated" : "Tower retreated");
                noticeTime = 2.4F;
            }
        };
        if (GamePressed(input, KeyDown(window, GLFW_KEY_X) || KeyDown(window, GLFW_KEY_DELETE),
                        input.retreatDown)) {
            retreat();
            input.leftClick.reset();
        }
        const HudLayout hud = MakeHudLayout(windowWidth, windowHeight);
        const auto onPanel = [&](glm::vec2 point) {
            return deployment.Stage() != DeploymentStage::Idle && hud.panel.Contains(point);
        };
        const bool cameraDrag = input.rightDown || input.middleDown;
        std::optional<TileCoord> hovered;
        if (!mouseCaptured && !cameraDrag && inside(input.cursor) && !hud.HitCard(input.cursor) &&
            !hud.box.Contains(input.cursor) && !hud.pad.Contains(input.cursor) &&
            !hud.cost.Contains(input.cursor) && !onPanel(input.cursor)) {
            if (const auto locked = deployment.Locked()) {
                if (const auto facing = facingAt(*locked, input.cursor)) {
                    deployment.Aim(*facing);
                }
            } else if (deployment.Preset() || deployment.Stage() == DeploymentStage::BoxHover ||
                       deployment.Stage() == DeploymentStage::PadHover) {
                hovered = deployment.Preset() ? towerTileAt(input.cursor) : PickTile(rayAt(input.cursor), grid);
            }
        }

        const auto click = std::exchange(input.leftClick, std::nullopt);
        if (click && !cameraDrag && inside(*click)) {
            if (const auto card = hud.HitCard(*click)) {
                const auto result = deployment.Select(game, *card);
                notice = PlacementMessage(result);
                noticeTime = result == Game::Placement::Allowed ? 0.0F : 2.4F;
            } else if (hud.box.Contains(*click)) {
                const auto result = deployment.SelectBox(game);
                notice = PlacementMessage(result);
                noticeTime = result == Game::Placement::Allowed ? 0.0F : 2.4F;
            } else if (hud.pad.Contains(*click)) {
                const auto result = deployment.SelectPad(game);
                notice = PlacementMessage(result);
                noticeTime = result == Game::Placement::Allowed ? 0.0F : 2.4F;
            } else if (onPanel(*click) || hud.cost.Contains(*click)) {
                if (deployment.InspectedCell() && hud.retreat.Contains(*click)) {
                    retreat();
                }
            } else if (const auto locked = deployment.Locked()) {
                if (const auto facing = facingAt(*locked, *click)) {
                    deployment.Aim(*facing);
                    const auto result = deployment.Confirm(game);
                    notice = PlacementMessage(result);
                    noticeTime = 2.4F;
                } else {
                    notice = "Bring the selected tile into view | F for overview";
                    noticeTime = 2.4F;
                }
            } else if (deployment.Preset()) {
                const auto clickedTile = towerTileAt(*click);
                const auto result = clickedTile ? deployment.Lock(game, *clickedTile)
                                                : Game::Placement::OutsideMap;
                notice = PlacementMessage(result);
                noticeTime = result == Game::Placement::Allowed ? 0.0F : 2.4F;
            } else if (deployment.Stage() == DeploymentStage::BoxHover) {
                const auto tile = PickTile(rayAt(*click), grid);
                const auto result = tile ? deployment.ConfirmBox(game, *tile) : Game::Placement::OutsideMap;
                notice = result == Game::Placement::Allowed ? "Box placed | Routes updated"
                                                            : PlacementMessage(result);
                noticeTime = 2.4F;
            } else if (deployment.Stage() == DeploymentStage::PadHover) {
                const auto tile = PickTile(rayAt(*click), grid);
                const auto result = tile ? deployment.ConfirmPad(game, *tile) : Game::Placement::OutsideMap;
                notice = result == Game::Placement::Allowed ? "Float pad placed | Deploy either tower"
                                                            : PlacementMessage(result);
                noticeTime = 2.4F;
            } else {
                const auto hit = PickInspection(rayAt(*click), game);
                if (hit.enemy) {
                    deployment.InspectEnemy(game, *hit.enemy);
                } else {
                    deployment.Inspect(game, hit.cell);
                }
                if (deployment.Stage() != DeploymentStage::InspectingTower &&
                    (deployment.InspectedCell() || deployment.InspectedEnemy())) {
                    camera.HoldView();
                }
                if (deployment.Stage() == DeploymentStage::InspectingTower &&
                    camera.GetMode() == Camera::Mode::Manual) {
                    cameraSelection.reset();
                }
                noticeTime = 0.0F;
            }
        }

        const auto selected = deployment.Stage() == DeploymentStage::InspectingTower
            ? deployment.InspectedCell() : std::nullopt;
        if (selected && selected != cameraSelection) {
            cinematic.Stop(camera);
            camera.FocusOn(game.TowerBase(*selected) + glm::vec3{0.0F, 0.42F, 0.0F});
        } else if (wasInspecting && !deployment.InspectedCell() && !deployment.InspectedEnemy()) {
            camera.ReturnToOverview();
        }
        cameraSelection = selected;

        if (!bench6aCsvPath.empty()) {
            if (bench6aIndex >= bench6aEnd) {
                bench6aOut.close();
                glfwSetWindowShouldClose(window, GLFW_TRUE);
            } else {
                const auto& c = bench6aCases[bench6aIndex];
                if (!bench6aConfigured) {
                    if (profileDam) {
                        switchLevel(LevelId::FungiOldDam);
                        game.PlaceTower({{1, 2}, TowerPreset::Fan, Facing::South});
                        game.PlaceTower({{5, 3}, TowerPreset::Fan, Facing::South});
                        game.PlaceTower({{6, 4}, TowerPreset::Push, Facing::West});
                        game.PlaceTower({{12, 2}, TowerPreset::Fan, Facing::South});
                        game.PlaceTower({{12, 3}, TowerPreset::Slow, Facing::West});
                        game.PlaceBox({5, 1});
                        game.ForceEnvironment(EnvironmentState::Normal, TideDirection::Rising);
                        game.StartWave();
                        for (int step = 0; step < 85; ++step) game.Update(0.08F);
                    } else if (profileCombat) {
                        game.Reset();
                        renderer.ResetCombatVfx();
                        renderer.ResetClouds();
                        ++renderSettings.water.resetFluidEpoch;
                        if (profileStep16a) {
                            cinematic.Stop(camera);
                            renderer.ResetReplayHistory();
                        }
                        buildVfxScene();
                        if (profileStep16a) cinematic.Toggle(camera);
                    } else if (!benchTowersPlaced || profileStep13b || profileStep14b || profileStep14c) {
                        if (profileStep13b || profileStep14b || profileStep14c) {
                            game.Reset();
                            renderer.ResetClouds();
                            ++renderSettings.water.resetFluidEpoch;
                        }
                        const std::array<std::pair<TowerPreset, Facing>, 4> wanted{{
                            {TowerPreset::Line, Facing::East},
                            {TowerPreset::Fan, Facing::South},
                            {TowerPreset::Push, Facing::West},
                            {TowerPreset::Pull, Facing::North},
                        }};
                        std::size_t placed = 0;
                        for (int z = 1; z < grid.CellsZ() - 1 && placed < wanted.size(); ++z) {
                            for (int x = 2; x < grid.CellsX() - 2 && placed < wanted.size(); x += 3) {
                                const TileCoord cell{x, z};
                                if (game.CheckPlacement(cell, wanted[placed].first) == Game::Placement::Allowed) {
                                    game.PlaceTower({cell, wanted[placed].first, wanted[placed].second});
                                    ++placed;
                                }
                            }
                        }
                        game.ForceEnvironment(c.env, TideDirection::Rising);
                        game.StartWave();
                        for (int step = 0; step < 45; ++step) {
                            game.Update(0.08F);
                        }
                        game.TogglePause();
                        benchTowersPlaced = true;
                    }
                    if (c.maximize) {
                        glfwMaximizeWindow(window);
                    } else {
                        glfwRestoreWindow(window);
                        glfwSetWindowSize(window, captureStep16a ? 640 : 1280, captureStep16a ? 360 : 880);
                    }
                    ApplyQualityPreset(renderSettings, c.preset);
                    if (profileDam) {
                        applyLevelAtmosphere(LevelId::FungiOldDam);
                        renderSettings.portal.mode = PortalRenderMode::TruePerspective;
                        renderSettings.portal.obliqueClip = true;
                        renderSettings.portal.resolution = 512;
                        if (profileStep20a) {
                            renderSettings.ssss.enabled = c.ssssEnabled;
                        }
                        camera.ReturnToOverview();
                        camera.Update(1.0F);
                    }
                    if (profileStep16a) {
                        renderSettings.taa.temporalRejection = c.step16aEnabled;
                        renderSettings.ssr.smoothConfidence = c.step16aEnabled;
                        renderSettings.taa.viewRejection = temporalView == "taa";
                        renderSettings.ssr.viewConfidence = temporalView == "ssr";
                        if (captureStep16a) {
                            // Compare temporal shading with the same exposure and unblurred focus.
                            renderSettings.autoExposure.enabled = false;
                            renderSettings.dof.enabled = false;
                            renderSettings.motionBlur.enabled = false;
                            cinematicControls.speed = 0.65F;
                        }
                    }
                    if (!profileStep16b && !profileDam) {
                        renderSettings.ltc.enabled = profileCombat || (profileStep14c && c.enableLtc);
                        if (!profileCombat) renderSettings.combatVfx = {};
                    }
                    if (profileStep14b) {
                        renderSettings.shadows.azimuth = 270.0F;
                        renderSettings.shadows.elevation = c.sunElevation;
                    } else if (!profileStep14c && !profileCombat && !profileStep16b && !profileDam) {
                        renderSettings.clouds = {};
                    }
                    if (profileVxgi) {
                        renderSettings.giMode = c.giMode;
                        renderSettings.vxgi.filter = c.vxgiFilter;
                    } else if (profileStep9a || profileStep9b || profileStep10a || profileStep10b ||
                               profileStep11a || profileStep11b || profileStep12a || profileStep12b ||
                               profileStep13a || profileStep13b) {
                        renderSettings.giMode = GiMode::Ssgi;
                    }
                    if (c.useVolOverride) {
                        renderSettings.volumetric.mode = c.volOverride;
                        renderSettings.volumetric.enabled = c.volOverride != VolumetricMode::Off;
                    }
                    if (c.useMdiOverride) {
                        renderSettings.gpuDriven.enabled = c.mdiEnabled;
                        renderSettings.gpuDriven.stressInstances = c.stressInstances;
                    }
                    if (c.useSsrOverride) {
                        renderSettings.ssr.traceMode = c.ssrMode;
                    }
                    if (!profileStep9a && !profileStep9b && !profileStep10a && !profileStep10b &&
                        !profileStep11a && !profileStep11b && !profileStep12a && !profileStep12b &&
                        !profileStep13a && !profileStep13b && !profileVxgi && !profileStep14b && !profileStep14c &&
                        !profileCombat && !profileDam) {
                        renderSettings.giMode = GiMode::Off;
                        renderSettings.pom.enabled = false;
                    }
                    if (!profileCombat && !profileDam) {
                        if ((c.wetEbbScenario || profileStep14b || profileStep14c) && game.IsPaused()) {
                            game.TogglePause();
                        } else if (!c.wetEbbScenario && !game.IsPaused()) {
                            game.TogglePause();
                        }
                    } else if (profileDam && game.IsPaused()) {
                        game.TogglePause();
                    }
                    game.ForceEnvironment(c.env, TideDirection::Rising);
                    if (profileStep13b || profileStep14b) {
                        camera.ReturnToOverview();
                        camera.Update(1.0F);
                    }
                    if (c.lowAngleOcc) {
                        camera.FocusOn(glm::vec3{-1.5F, -0.65F, 0.8F});
                        camera.Update(1.0F);
                        camera.Orbit(18.0F, -108.0F);
                        camera.Zoom(0.75F);
                        camera.Update(1.0F);
                    } else if (profileStep14b) {
                        camera.FocusOn(glm::vec3{0.0F, 2.8F, 0.0F});
                        camera.Update(1.0F);
                        camera.Orbit(0.0F, -120.0F);
                        camera.Zoom(-0.35F);
                    } else if (profileStep13b || profileDam) {
                        // The paired overview cases use the same default board framing.
                    } else if (!profileStep12a && !profileStep12b && !profileCombat && !game.Towers().empty()) {
                        camera.FocusOn(game.TowerBase(game.Towers().front().placement.cell) + glm::vec3{0.0F, 0.42F, 0.0F});
                        camera.Update(1.0F);
                    } else if (profileStep12a || profileStep12b) {
                        camera.ReturnToOverview();
                        camera.Zoom(-0.55F);
                        camera.Update(1.0F);
                    }
                    bench6aFrame = 0;
                    b6Atmo.clear(); b6GpuCull.clear(); b6Shadow.clear(); b6SpotShadow.clear(); b6Geom.clear(); b6HiZ.clear(); b6Decal.clear(); b6Cull.clear(); b6Ssao.clear();
                    b6Def.clear(); b6Sky.clear(); b6Ssr.clear(); b6Ssgi.clear(); b6Fluid.clear(); b6Water.clear();
                    vxgiInjectSamples.clear();
                    vxgiTraceSamples.clear();
                    cloudSamples.clear();
                    cloudShadowSamples.clear();
                    vfxComputeSamples.clear();
                    wboitSamples.clear();
                    portalSamples.clear();
                    ssssSamples.clear();
                    b6Vol.clear(); b6Dof.clear(); b6Taa.clear(); b6Mb.clear(); b6Ae.clear(); b6Bloom.clear();
                    b6Pres.clear(); b6Fxaa.clear(); b6Over.clear(); b6Total.clear(); b6Frame.clear();
                    bench6aConfigured = true;
                }
                if (c.dynamicSun) {
                    renderSettings.shadows.elevation = 8.0F + 40.0F * (0.5F + 0.5F * std::sin(static_cast<float>(bench6aFrame) * 0.06F));
                }
                if (c.wetEbbScenario) {
                    if (bench6aFrame == 1) {
                        game.ForceEnvironment(EnvironmentState::Tide, TideDirection::Rising);
                        renderSettings.terrain.dryRate = 0.06F;
                    } else if (bench6aFrame == 35) {
                        game.ForceEnvironment(EnvironmentState::Tide, TideDirection::Ebbing);
                    }
                }
                if (profileStep16a && bench6aFrame == (captureStep16a ? 74 : 60)) {
                    game.ForceEnvironment(EnvironmentState::Tide, TideDirection::Rising);
                }
                if (profileStep16a && bench6aFrame == (captureStep16a ? 225 : 90)) {
                    game.ForceEnvironment(EnvironmentState::Tide, TideDirection::Ebbing);
                }
                ++bench6aFrame;
                if (bench6aFrame > 60 && gpuTimer.Latest()) {
                    const auto& s = *gpuTimer.Latest();
                    b6Atmo.push_back(s.atmosphere);
                    b6GpuCull.push_back(s.gpuCull);
                    b6Shadow.push_back(s.shadow);
                    b6SpotShadow.push_back(s.spotShadow);
                    b6Geom.push_back(s.opaque);
                    b6HiZ.push_back(s.hizBuild);
                    b6Decal.push_back(s.decal);
                    b6Cull.push_back(s.tileCull);
                    b6Ssao.push_back(s.ssao);
                    b6Def.push_back(s.path == RenderPath::DeferredPbr ? s.deferredLight : 0.0);
                    b6Sky.push_back(s.skybox);
                    b6Ssr.push_back(s.ssr);
                    b6Ssgi.push_back(s.ssgi);
                    vxgiInjectSamples.push_back(s.vxgiInject);
                    vxgiTraceSamples.push_back(s.vxgiTrace);
                    cloudSamples.push_back(s.clouds);
                    cloudShadowSamples.push_back(s.cloudShadow);
                    vfxComputeSamples.push_back(s.vfxCompute);
                    wboitSamples.push_back(s.wboit);
                    portalSamples.push_back(s.portal);
                    ssssSamples.push_back(s.path == RenderPath::DeferredPbr ? s.ssss : 0.0);
                    b6Fluid.push_back(s.fluidSim);
                    b6Water.push_back(s.water);
                    b6Vol.push_back(s.volumetric);
                    b6Dof.push_back(s.dof);
                    b6Taa.push_back(s.taa);
                    b6Mb.push_back(s.motionBlur);
                    b6Ae.push_back(s.autoExposure);
                    b6Bloom.push_back(s.bloom);
                    b6Pres.push_back(s.present);
                    b6Fxaa.push_back(s.fxaa);
                    b6Over.push_back(s.overlay);
                    b6Total.push_back(s.total);
                    b6Frame.push_back(realDeltaSeconds * 1000.0);
                }
                if (b6Total.size() >= (captureStep16a ? 220U : 60U)) {
                    auto median = [](std::vector<double>& v) {
                        std::sort(v.begin(), v.end());
                        return v[v.size() / 2];
                    };
                    const double fm = median(b6Frame);
                    const double fps = fm > 0.001 ? 1000.0 / fm : 0.0;
                    const glm::ivec2 renderSize = renderer.Pipeline().Size();
                    char line[620];
                    const char* label = (profileStep11a || profileStep11b || profileStep12a || profileStep12b || profileStep13a || profileStep13b || profileVxgi || profileStep14b || profileStep14c || profileCombat || profileDam) ? c.label.c_str() :
                        (profileStep10b ?
                        (c.preset == QualityPreset::HighPerformance ? "High / Step 10B / 2.5K" :
                                                                    "Showcase Ultra / Step 10B / 2.5K") :
                        (profileStep10a ?
                        (c.preset == QualityPreset::HighPerformance ? "High / Step 10A / 2.5K" :
                                                                    "Showcase Ultra / Step 10A / 2.5K") :
                        (profileStep9b ?
                        (c.preset == QualityPreset::HighPerformance ? "High / TAA / 2.5K" :
                                                                    "Showcase Ultra / TAA / 2.5K") :
                        (profileStep9a ?
                        (c.preset == QualityPreset::HighPerformance ? "High / SSGI + POM / 2.5K" :
                                                                    "Showcase Ultra / SSGI + POM / 2.5K") : c.label.c_str()))));
                    std::snprintf(line, sizeof(line),
                                  "%s,%dx%d,%dx%d,%zu,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.1f",
                                  label, framebufferWidth, framebufferHeight, renderSize.x, renderSize.y,
                                  game.Towers().size(),
                                  renderer.SpotShadows().ActiveSlotCount(),
                                  median(b6Shadow), median(b6SpotShadow), median(b6Geom), median(b6Cull), median(b6Ssao),
                                  median(b6Def), median(b6Sky), median(b6Ssr), median(b6Fluid), median(b6Water),
                                  median(b6Vol), median(b6Dof), median(b6Bloom), median(b6Pres), median(b6Fxaa), median(b6Over),
                                  median(b6Total), fm, fps);
                    char extra[260]{};
                    if (profileDam) {
                        const auto gStats = renderer.GpuDrivenStatsNow(renderSettings);
                        std::snprintf(extra, sizeof(extra),
                                      ",%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%d,%d,%d",
                                      median(b6Ssgi), median(b6Taa), median(b6Mb), median(b6Ae), median(b6Decal),
                                      median(b6Atmo), median(b6GpuCull), median(b6HiZ),
                                      median(vxgiInjectSamples), median(vxgiTraceSamples),
                                      median(cloudSamples), median(cloudShadowSamples),
                                      median(vfxComputeSamples), median(wboitSamples), median(portalSamples),
                                      median(ssssSamples),
                                      gStats.staticDrawCalls, gStats.totalSubmeshInstances, gStats.visibleSubmeshInstances);
                    } else if (profileStep16a) {
                        std::snprintf(extra, sizeof(extra), ",%.3f,%.3f,%s",
                                      median(b6Taa), median(b6Ssr), c.step16aEnabled ? "On" : "Off");
                    } else if (profileStep15) {
                        const auto frozen = std::count_if(game.Towers().begin(), game.Towers().end(), [](const auto& t) { return t.IsFrozen(); });
                        std::snprintf(extra, sizeof(extra), ",%.3f,%.3f,%zu",
                                      median(vfxComputeSamples), median(wboitSamples), static_cast<std::size_t>(frozen));
                    } else if (profileStep14c) {
                        std::snprintf(extra, sizeof(extra), ",%d", renderer.ActiveLtcLights());
                    } else if (profileStep14b) {
                        std::snprintf(extra, sizeof(extra), ",%.3f,%.3f",
                                      median(cloudSamples), median(cloudShadowSamples));
                    } else if (profileStep16b) {
                        std::snprintf(extra, sizeof(extra), ",%.3f,%.3f,%.3f",
                                      median(vxgiInjectSamples), median(vxgiTraceSamples), renderer.Voxels().TextureMiB());
                    } else if (profileStep14a) {
                        std::snprintf(extra, sizeof(extra), ",%.3f,%.3f,%.3f",
                                      median(b6Ssgi), median(vxgiInjectSamples), median(vxgiTraceSamples));
                    } else if (profileStep13b) {
                        const auto gStats = renderer.GpuDrivenStatsNow(renderSettings);
                        const int ssrBudget = c.ssrMode == SsrTraceMode::HiZ13B
                            ? renderSettings.ssr.hierarchySteps : renderSettings.ssr.maxSteps;
                        std::snprintf(extra, sizeof(extra), ",%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%d,%d,%d,%d,%d,%d,%d",
                                      median(b6Ssgi), median(b6Taa), median(b6Mb), median(b6Ae), median(b6Decal),
                                      median(b6Atmo), median(b6GpuCull), median(b6HiZ),
                                      gStats.staticDrawCalls, gStats.totalSubmeshInstances,
                                      gStats.frustumCulledInstances, gStats.occlusionCulledInstances,
                                      gStats.visibleSubmeshInstances, gStats.pass2VisibleInstances, ssrBudget);
                    } else if (profileStep12a || profileStep12b || profileStep13a) {
                        const auto gStats = renderer.GpuDrivenStatsNow(renderSettings);
                        std::snprintf(extra, sizeof(extra), ",%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%d,%d,%d",
                                      median(b6Ssgi), median(b6Taa), median(b6Mb), median(b6Ae), median(b6Decal),
                                      median(b6Atmo), median(b6GpuCull),
                                      gStats.staticDrawCalls, gStats.totalSubmeshInstances, gStats.visibleSubmeshInstances);
                    } else if (profileStep11a || profileStep11b) {
                        std::snprintf(extra, sizeof(extra), ",%.3f,%.3f,%.3f,%.3f,%.3f,%.3f",
                                      median(b6Ssgi), median(b6Taa), median(b6Mb), median(b6Ae), median(b6Decal), median(b6Atmo));
                    } else if (profileStep10b) {
                        std::snprintf(extra, sizeof(extra), ",%.3f,%.3f,%.3f,%.3f,%.3f",
                                      median(b6Ssgi), median(b6Taa), median(b6Mb), median(b6Ae), median(b6Decal));
                    } else if (profileStep10a) {
                        std::snprintf(extra, sizeof(extra), ",%.3f,%.3f,%.3f,%.3f",
                                      median(b6Ssgi), median(b6Taa), median(b6Mb), median(b6Ae));
                    } else if (profileStep9b) {
                        std::snprintf(extra, sizeof(extra), ",%.3f,%.3f", median(b6Ssgi), median(b6Taa));
                    } else if (profileStep9a) {
                        std::snprintf(extra, sizeof(extra), ",%.3f", median(b6Ssgi));
                    }
                    bench6aOut << line << extra << '\n' << std::flush;
                    std::cout << "[PROFILE] " << line << extra << '\n';
                    ++bench6aIndex;
                    bench6aConfigured = false;
                }
            }
        }
        if (!benchCsvPath.empty()) {
            if (benchIndex >= benchCases.size()) {
                benchOut.close();
                glfwSetWindowShouldClose(window, GLFW_TRUE);
            } else {
                const auto& c = benchCases[benchIndex];
                if (!benchConfigured) {
                    game.ForceEnvironment(c.env, TideDirection::Rising);
                    renderSettings.water.mode = c.waterMode;
                    renderSettings.water.viewDepth = c.viewDepth;
                    renderSettings.particles.mode = c.particleMode;
                    renderSettings.particles.count = c.particleCount;
                    showFields = c.showWind;
                    if (c.env == EnvironmentState::Tide) {
                        for (int step = 0; step < 60; ++step) {
                            game.Update(0.05F);
                        }
                    }
                    benchFrame = 0;
                    benchWater.clear();
                    benchPComp.clear();
                    benchPDraw.clear();
                    benchGpuTotal.clear();
                    benchCpuFrame.clear();
                    benchConfigured = true;
                }
                ++benchFrame;
                if (benchFrame > 15 && gpuTimer.Latest()) {
                    const auto& s = *gpuTimer.Latest();
                    benchWater.push_back(s.water);
                    benchPComp.push_back(s.particleCompute);
                    benchPDraw.push_back(s.particleDraw);
                    benchGpuTotal.push_back(s.total);
                    benchCpuFrame.push_back(realDeltaSeconds * 1000.0);
                }
                if (benchWater.size() >= 25) {
                    auto median = [](std::vector<double>& v) {
                        std::sort(v.begin(), v.end());
                        return v[v.size() / 2];
                    };
                    const double waterMs = median(benchWater);
                    const double pCompMs = median(benchPComp);
                    const double pDrawMs = median(benchPDraw);
                    const double totalGpuMs = median(benchGpuTotal);
                    const double frameMs = median(benchCpuFrame);
                    const double fps = frameMs > 0.001 ? 1000.0 / frameMs : 0.0;
                    char line[256];
                    std::snprintf(line, sizeof(line), "%s,%s,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%.1f\n",
                                  c.label, c.particleMode == ParticleMode::GpuCompute ? "GPU Compute" : "CPU Legacy",
                                  c.env == EnvironmentState::OriginiumStorm ? c.particleCount : 0,
                                  waterMs, pCompMs, pDrawMs, totalGpuMs, frameMs, fps);
                    benchOut << line << std::flush;
                    std::cout << "[BENCH] " << line;
                    ++benchIndex;
                    benchConfigured = false;
                }
            }
        }
        UpdateTitle(window, game, deployment, noticeTime > 0.0F ? notice : nullptr, showFields,
                    party.Frame().Status(), title);
        gpuTimer.Poll();
        renderer.Draw(game, camera, deployment, hovered, hud, mouseCaptured ? glm::vec2{-1.0F} : input.cursor,
                      windowWidth, windowHeight, {framebufferWidth, framebufferHeight}, showFields,
                      party.Frame(), renderSettings, renderDebug.ShowsPreviews(),
                      profileStep16a ? 1.0F / 60.0F : deltaSeconds, gpuTimer);
        renderDebug.Draw(renderSettings, renderer.Pipeline(), gpuTimer, renderer.Shadows(),
                         renderer.SpotShadows(), renderer.Pbr(),
                         renderer.ActiveLightCount(), renderer.ActiveParticleCount(),
                         renderer.ActiveDecalCount(), renderer.GpuDrivenStatsNow(renderSettings),
                         &renderer.HiZ(), renderer.Voxels(), renderer.CloudShadowPreview(), renderer.ActiveLtcLights(),
                         renderer.ActiveVfxParticles(), renderer.ActiveVfxEffects(), cinematic, cinematicControls,
                         game.CurrentLevel(), requestedLevel, &renderer.Portals());
        if (requestedLevel && *requestedLevel != game.CurrentLevel()) {
            switchLevel(*requestedLevel);
        }
        gpuTimer.End();
        if (captureThinWall && ++thinWallFrame == 24) {
            const auto size = renderer.Pipeline().Size();
            const auto savePpm = [](const std::filesystem::path& path, glm::ivec2 extent,
                                    const std::vector<unsigned char>& pixels) {
                std::ofstream file(path, std::ios::binary);
                file << "P6\n" << extent.x << ' ' << extent.y << "\n255\n";
                const auto stride = static_cast<std::size_t>(extent.x) * 3;
                for (int y = extent.y - 1; y >= 0; --y) {
                    file.write(reinterpret_cast<const char*>(pixels.data() + static_cast<std::size_t>(y) * stride),
                               static_cast<std::streamsize>(stride));
                }
            };
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            const glm::ivec2 display{framebufferWidth, framebufferHeight};
            std::vector<unsigned char> pixels(static_cast<std::size_t>(display.x) * display.y * 3);
            glReadPixels(0, 0, display.x, display.y, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
            savePpm(thinWallDir / "scene.ppm", display, pixels);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, renderer.Pipeline().SceneFramebuffer());
            const auto count = static_cast<std::size_t>(size.x) * size.y;
            std::vector<float> samples(count * 3);
            glReadPixels(0, 0, size.x, size.y, GL_RGB, GL_FLOAT, samples.data());
            std::ofstream hdrFile(thinWallDir / "indirect.f32", std::ios::binary);
            hdrFile.write(reinterpret_cast<const char*>(samples.data()), static_cast<std::streamsize>(count * 3 * sizeof(float)));
            glReadPixels(0, 0, size.x, size.y, GL_DEPTH_COMPONENT, GL_FLOAT, samples.data());
            std::ofstream depthFile(thinWallDir / "depth.f32", std::ios::binary);
            depthFile.write(reinterpret_cast<const char*>(samples.data()), static_cast<std::streamsize>(count * sizeof(float)));
            glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
            std::ofstream meta(thinWallDir / "camera.txt");
            meta.precision(9);
            const glm::mat4 vp = camera.Projection() * camera.View();
            meta << size.x << ' ' << size.y << '\n';
            for (int column = 0; column < 4; ++column) {
                for (int row = 0; row < 4; ++row) meta << vp[column][row] << ' ';
            }
            meta << '\n';
            if (renderer.Voxels().HasDirectionalMips()) {
                auto slice = renderSettings.vxgi;
                slice.mip = 4;
                slice.slice = 14;
                const glm::ivec2 extent{256, 128};
                pixels.resize(static_cast<std::size_t>(extent.x) * extent.y * 3);
                for (const auto face : {VxgiSlice::PositiveX, VxgiSlice::NegativeX}) {
                    slice.sliceSource = face;
                    renderer.Voxels().Preview(slice);
                    glMemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT);
                    glGetTextureImage(renderer.Voxels().SliceTexture(), 0, GL_RGB, GL_UNSIGNED_BYTE,
                                      static_cast<GLsizei>(pixels.size()), pixels.data());
                    savePpm(thinWallDir / (face == VxgiSlice::PositiveX ? "pos-x.ppm" : "neg-x.ppm"), extent, pixels);
                }
            }
            glPixelStorei(GL_PACK_ALIGNMENT, 4);
            glfwSetWindowShouldClose(window, GLFW_TRUE);
        }
        if (captureStep16a && bench6aConfigured && (temporalView.empty() || bench6aFrame % 8 == 0)) {
            // Readback is only for reference frames. Run the CSV benchmark without capture.
            const auto number = std::to_string(1000 + bench6aFrame).substr(1);
            const auto path = temporalCaptureDir / (std::to_string(bench6aIndex) + "-" + number + ".ppm");
            const auto stride = static_cast<std::size_t>(framebufferWidth) * 3;
            std::vector<char> rgb(stride * static_cast<std::size_t>(framebufferHeight));
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, framebufferWidth, framebufferHeight, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());
            glPixelStorei(GL_PACK_ALIGNMENT, 4);
            std::ofstream image(path, std::ios::binary);
            image << "P6\n" << framebufferWidth << ' ' << framebufferHeight << "\n255\n";
            for (int y = framebufferHeight - 1; y >= 0; --y) {
                image.write(rgb.data() + static_cast<std::size_t>(y) * stride, static_cast<std::streamsize>(stride));
            }
        }
        glfwSwapBuffers(window);
    }

    party.Reset();
    // Complete submitted frames before deleting the renderer's GL objects.
    glFinish();
    glUseProgram(0);
    glBindTextureUnit(0, 0);
    glBindTextureUnit(1, 0);
    glBindTextureUnit(2, 0);
    glBindTextureUnit(3, 0);

}

} // namespace

int main() {
    if (glfwInit() != GLFW_TRUE) {
        std::cerr << "GLFW initialization failed.\n";
        return 1;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_SAMPLES, 0);
    glfwWindowHint(GLFW_DEPTH_BITS, 24);
#ifndef NDEBUG
    glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
#endif
    GLFWwindow* window = glfwCreateWindow(kWindowWidth, kWindowHeight, "3D Tower Defense",
                                          nullptr, nullptr);
    if (window == nullptr) {
        std::cerr << "Could not create an OpenGL 4.5 Core window.\n";
        glfwTerminate();
        return 1;
    }

    glfwMakeContextCurrent(window);
    glfwSetWindowSizeLimits(window, 640, 360, GLFW_DONT_CARE, GLFW_DONT_CARE);
    glfwSwapInterval(1);
    int result = 0;

    if (gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) == 0) {
        std::cerr << "GLAD could not load OpenGL functions.\n";
        result = 1;
    } else {
#ifndef NDEBUG
        glEnable(GL_DEBUG_OUTPUT);
        glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
        glDebugMessageCallback(ReportGlError, nullptr);
#endif
        std::cout << "OpenGL: " << glGetString(GL_VERSION) << '\n'
                  << "Renderer: " << glGetString(GL_RENDERER) << '\n';
        try {
            Run(window);
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            result = 1;
        }
    }

    glfwDestroyWindow(window);
    glfwTerminate();
    return result;
}
