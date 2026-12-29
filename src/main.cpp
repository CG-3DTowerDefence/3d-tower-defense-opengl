#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#ifdef _WIN32
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 0x00000001;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

#include "BattleAudio.h"
#include "GameSettings.h"
#include "FieldGuide.h"
#include "GuidePreview.h"
#include "BattleHud.h"
#include "CampaignMenu.h"
#include "Camera.h"
#include "Deployment.h"
#include "DeathGhostVisual.h"
#include "Game.h"
#include "LevelJson.h"
#include "LevelEditor.h"
#include "PartyMode.h"
#include "Picking.h"
#include "RenderDebugPanel.h"
#include "RenderingBenchmark.h"
#include "SceneRenderer.h"

#include <GLFW/glfw3.h>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#ifndef TD_SHADER_DIR
#error "TD_SHADER_DIR is required; configure the project with CMake."
#endif

namespace {

constexpr int kWindowWidth = 1280;
constexpr int kWindowHeight = 720;

#ifndef NDEBUG
void APIENTRY ReportGlError(GLenum source, GLenum type, GLuint, GLenum, GLsizei, const GLchar* message, const void* userData) {
    if (source == GL_DEBUG_SOURCE_SHADER_COMPILER && Shader::IsReloading()) return;
    if (type == GL_DEBUG_TYPE_ERROR || type == GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR) {
        ++*const_cast<int*>(static_cast<const int*>(userData));
        std::cerr << "OpenGL debug: " << message << '\n';
    }
}
#endif

std::filesystem::path ShaderDirectory() {
    std::wstring overridePath(32768, L'\0');
    const auto overrideLength = GetEnvironmentVariableW(L"TD_ASSET_DIR", overridePath.data(),
                                                       static_cast<DWORD>(overridePath.size()));
    if (overrideLength > 0 && overrideLength < overridePath.size()) {
        overridePath.resize(overrideLength);
        return std::filesystem::absolute(std::filesystem::path(overridePath) / "shaders");
    }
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
    bool skillDown = false;
    bool modeDown = false;
    std::array<bool, 8> classKeys{};
    bool partyDown = false;
    bool cinematicDown = false;
    bool debugDown = false;
    bool cheatDown = false;
    bool levelDown = false;
    bool keyboardCaptured = false;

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

void UpdateCamera(GLFWwindow* window, Input& input, Camera& camera, float deltaSeconds, const GameSettings& preferences) {
    camera.Orbit(input.orbitDelta.x * preferences.OrbitSpeed(), input.orbitDelta.y * preferences.OrbitSpeed());
    input.orbitDelta = glm::vec2{0.0F};

    const auto key = [&](int code) { return static_cast<float>(!input.keyboardCaptured && KeyDown(window, code)); };
    const float right = key(GLFW_KEY_D) - key(GLFW_KEY_A);
    const float forward = key(GLFW_KEY_W) - key(GLFW_KEY_S);
    camera.Pan(right, forward, deltaSeconds * preferences.PanSpeed());

    const float zoomKeys = key(GLFW_KEY_E) - key(GLFW_KEY_Q);
    camera.Zoom((zoomKeys * deltaSeconds + static_cast<float>(input.scroll) * 0.15F) * preferences.ZoomSpeed());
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
            if (const auto cls = deployment.Class()) {
                if (td::CanDeployOn(*cls, td::TileKind::HighGround)) {
                    return td::CanDeployOn(*cls, td::TileKind::Ground) ? "Pick a deployment tile or float pad"
                                                                     : "Pick a high tile or float pad";
                }
                return td::CanDeployOn(*cls, td::TileKind::Fence) ? "Pick a ground tile, fence or float pad"
                                                                 : "Pick a ground deployment tile or float pad";
            }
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

void UpdateTitle(GLFWwindow* window, const Game& game, const Deployment& deployment,
                 std::string_view levelLabel, const char* notice,
                 bool showFields, const char* partyStatus, const char* photoLabel, std::string& previous) {
    std::string title = "3D Tower Defense | ";
    title += levelLabel;
    if (photoLabel) {
        title += " | 摄影 · ";
        title += photoLabel;
    }
    title += " | ";
    title += PhaseMessage(game.GetPhase());
    title += " | ";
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
    Game game;
    // 实窗新局：启用 8 职业规则集（Game 构造默认仍为 Legacy5，无窗口回归零影响）
    game.SetTowerRuleset(Game::TowerRuleset::Classes8);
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
    char deathGhostStyle[32]{};
    if (const DWORD styleLength = GetEnvironmentVariableA("TD_DEATH_GHOST_VISUAL", deathGhostStyle,
                                                          sizeof(deathGhostStyle))) {
        std::wstring captureOutput(32768, L'\0');
        const DWORD outputLength = GetEnvironmentVariableW(L"TD_DEATH_GHOST_OUTPUT", captureOutput.data(),
                                                           static_cast<DWORD>(captureOutput.size()));
        if (styleLength >= sizeof(deathGhostStyle) || outputLength == 0 || outputLength >= captureOutput.size()) {
            throw std::invalid_argument("Invalid death ghost capture style or output directory.");
        }
        captureOutput.resize(outputLength);
        RunDeathGhostVisual(window, shaderDir, hdr, deathGhostStyle, captureOutput);
        return;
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
    BattleAudio audio(shaderDir.parent_path() / "audio" / "battle");
    // Close MCI before BattleAudio releases the thread's COM apartment.
    PartyMode party(shaderDir.parent_path() / "audio");
    bool musicDown = false, effectsDown = false;
    bool quieterDown = false, louderDown = false;
    SceneRenderer renderer(shaderDir, hdr, grid);
    GpuTimer gpuTimer;
    RenderSettings renderSettings;
    ApplyQualityPreset(renderSettings, QualityPreset::HighPerformance);
    Input input;
    InputCallbacks inputCallbacks(window, input);
    // Install the ImGui callbacks after the game callbacks so its GLFW backend can chain them.
    RenderDebugPanel renderDebug(window);
    CampaignMenu menu;
    GameSettings preferences(window, renderSettings, audio);
    FieldGuide guide;
    GuidePreview preview(shaderDir);
    bool guideOpen = false;
    using Page = CampaignMenu::Page;
    using Action = CampaignMenu::Action;
    bool resumeOnClose = false;
    BattleHud battleHud;
    bool cheatOpen = false;
    bool deployHasAimed = false;
    std::cout << "WASD move | Q/E or wheel zoom | RMB/MMB drag rotate | F overview\n"
                 "LMB card, tile, then direction | RMB click backs up | Esc cancels or opens menu\n"
                 "Space start/pause/resume | Enter start | T speed | R restart | L lighten weight 2 | F6 music | F7 effects | F8 party mode\n"
                 "Click a placed tower or box to inspect it | X/Delete retreat | F1 rendering debug | F2 cheats | F3 level editor | F4 switch level | F5 reload shaders/level | H photo mode | F9 cinematic\n"
                 "V routes/wind\n";
    std::string title;
    const char* notice = nullptr;
    float noticeTime = 0.0F;
    std::optional<TileCoord> cameraSelection;
    bool showFields = false;
    double previousTime = glfwGetTime();

    const auto levelDir = shaderDir.parent_path() / "levels";
    auto levels = DiscoverLevelFiles(levelDir);
    std::optional<LevelFile> activeFile;
    std::optional<std::string> currentLevelSource;
    LevelEditor editor(game.GetTowerRuleset());
    glm::ivec2 lastEditorGridSize{0};
    bool hasAutosave = HasAutosaveDraft(levelDir);
    bool editorKey = false, undoKey = false, redoKey = false, rotateKey = false;
    bool saveKey = false, copyKey = false, pasteKey = false;
    bool categoryKeys[7]{};
    bool bracketLeftKey = false, bracketRightKey = false;
    bool pageUpKey = false, pageDownKey = false;
    bool suppressPaintUntilRelease = false;
    bool galleryKey = false;
    bool galleryWasPaused = false;
    const char* reloadError = nullptr;
    float reloadErrorTime = 0.0F;
    bool photoMode = false;
    bool photoKey = false;
    bool reloadKey = false;
    const auto reportReloadError = [&](const char* banner, const std::string& details) {
        reloadError = banner;
        reloadErrorTime = 5.0F;
        std::cerr << "Reload error: " << details << '\n';
    };
    const auto finishLevelChange = [&](std::optional<std::string> source) {
        cheatOpen = false;
        renderDebug.ResetPhotoControls();
        currentLevelSource = std::move(source);
        audio.Reset(game);
        deployment.Cancel();
        cameraSelection.reset();
        cinematic.Stop(camera);
        party.Reset();
        showFields = false;
        input.leftClick.reset();
        noticeTime = 0.0F;
        glm::vec3 levelMin = game.Grid().Min();
        levelMin.y = MapGrid::kBaseHeight;
        camera.SetBounds(levelMin, game.Grid().Max() + glm::vec3{0.0F, 0.8F, 0.0F},
                         game.Level().defaultAtmosphere.preset == AtmospherePreset::ClearDaylight);
        camera.ReturnToOverview();
        camera.Update(1.0F);
        renderer.RebuildForLevel(game);
    };
    const auto applyLevel = [&](LevelData level, std::optional<std::string> source) {
        AddBossToFinalStage(level);
        game.SetPlayableLevel(std::move(level));
        finishLevelChange(std::move(source));
    };
    const auto applyAtmosphere = [](RenderSettings& settings, const LevelAtmosphere& atmosphere) {
        settings.shadows.elevation = atmosphere.sunElevation;
        settings.shadows.azimuth = atmosphere.sunAzimuth;
        // The orbital deck receives sunlight redirected from the bright limb.
        if (atmosphere.preset == AtmospherePreset::ClearDaylight &&
            atmosphere.sunAzimuth == 128.0F && atmosphere.sunElevation == 58.0F) {
            settings.shadows.azimuth = 291.0F;
            settings.shadows.elevation = 52.0F;
        }
        settings.water.highGroundSpring = atmosphere.springsEnabled;
        settings.volumetric.overrideEnvDensity = atmosphere.overrideFogDensity;
        settings.volumetric.manualDensity = atmosphere.fogDensity;
    };
    const auto loadLevel = [](const LevelFile& file, std::optional<std::string>& source) {
        source = ReadLevelJson(file.path);
        if (!source) throw std::runtime_error("Level file is missing: " + file.path.u8string());
        return ParseLevelJson(*source, file.id);
    };
    const auto switchLevel = [&](const LevelFile& file) {
        std::optional<std::string> source;
        auto level = loadLevel(file, source);
        applyLevel(std::move(level), std::move(source));
        activeFile = file;
        applyAtmosphere(renderSettings, game.Level().defaultAtmosphere);
    };
    const auto openEditorDraft = [&] {
        // F3 should see the authored timeline, without runtime-only boss encounters.
        if (activeFile && activeFile->readOnly && currentLevelSource && game.Level().customId == kBossChallengeId) {
            editor.Load(ParseLevelJson(*currentLevelSource, activeFile->id), activeFile->key, true, false);
        } else {
            editor.Open(game, activeFile ? std::string_view{activeFile->key} : std::string_view{},
                        !activeFile || activeFile->readOnly);
        }
    };
    const auto enterEditor = [&] {
        levels = DiscoverLevelFiles(levelDir);
        hasAutosave = HasAutosaveDraft(levelDir);
        if (editor.HasPlaytestStash()) {
            if (!editor.RestoreFromPlaytest()) return;
            editor.RefreshPreview();
            renderer.RebuildForLevel(editor.Preview());
            glm::vec3 editMin = editor.Preview().Grid().Min();
            editMin.y = MapGrid::kBaseHeight;
            camera.SetBounds(editMin, editor.Preview().Grid().Max() + glm::vec3{0.0F, 0.8F, 0.0F});
        } else {
            openEditorDraft();
        }
        lastEditorGridSize = {editor.Preview().Grid().CellsX(), editor.Preview().Grid().CellsZ()};
        renderDebug.SetEditorActive(true);
        renderDebug.SetPlaytestActive(false);
        photoMode = false;
        renderDebug.SetSuppressed(false);
        cinematic.Stop(camera);
        deployment.Cancel();
        cameraSelection.reset();
        input.ClearMouse();
    };
    const auto leaveEditor = [&] {
        editor.Close();
        renderDebug.SetEditorActive(false);
        renderDebug.SetPlaytestActive(editor.HasPlaytestStash());
        input.ClearMouse();
    };
    const auto playDraft = [&] {
        const auto builtin = std::find_if(levels.begin(), levels.end(), [&](const LevelFile& file) {
            return file.readOnly && file.key == editor.SelectedKey();
        });
        if (!editor.StashForPlaytest(game)) return;
        renderDebug.SetEditorActive(false);
        renderDebug.SetPlaytestActive(true);
        input.ClearMouse();
        finishLevelChange(std::nullopt);
        activeFile = builtin == levels.end() ? std::nullopt : std::optional<LevelFile>{*builtin};
        applyAtmosphere(renderSettings, game.Level().defaultAtmosphere);
    };

    const auto reload = [&] {
        std::optional<std::string> source;
        std::optional<LevelData> changedLevel;
        try {
            if (activeFile) {
                source = ReadLevelJson(activeFile->path);
                if (source != currentLevelSource) {
                    if (!source) throw std::runtime_error("Level file was removed.");
                    changedLevel = ParseLevelJson(*source, activeFile->id);
                }
            }
        } catch (const std::exception& error) {
            reportReloadError("关卡重载失败，保留当前关卡", error.what());
            return;
        }
        std::string shaderError;
        if (!Shader::ReloadAll(shaderError)) {
            reportReloadError("着色器重载失败，保留原画面", shaderError);
            return;
        }
        reloadErrorTime = 0.0F;
        renderer.RebuildShaderAssets();
        if (changedLevel) {
            applyLevel(std::move(*changedLevel), std::move(source));
            applyAtmosphere(renderSettings, game.Level().defaultAtmosphere);
        } else renderer.ResetHistory();
        levels = DiscoverLevelFiles(levelDir);
        std::cout << (changedLevel ? "Reloaded shaders and level.\n" : "Reloaded shaders.\n");
    };

    char startOption[16]{};
    const DWORD presetLength = GetEnvironmentVariableA("TD_START_PRESET", startOption, sizeof(startOption));
    if (presetLength > 0 && presetLength < sizeof(startOption)) {
        const std::string_view preset{startOption, presetLength};
        if (preset == "legacy") ApplyQualityPreset(renderSettings, QualityPreset::Legacy);
        if (preset == "ultra") ApplyQualityPreset(renderSettings, QualityPreset::ShowcaseUltra);
    }
    if (levels.empty() || !levels.front().readOnly) {
        throw std::runtime_error("No playable built-in levels in " + levelDir.u8string());
    }
    switchLevel(levels.front());

    const auto restart = [&] {
        cheatOpen = false;
        game.Reset();
        audio.Reset(game);
        renderer.ResetHistory();
        cinematic.Stop(camera);
        party.Reset();
        showFields = false;
        deployment.Cancel();
        cameraSelection.reset();
        deployHasAimed = false;
        input.ClearMouse();
        camera.ReturnToOverview();
        noticeTime = 0.0F;
    };
    const auto closeMenu = [&] {
        if (resumeOnClose && game.IsPaused()) game.TogglePause();
        resumeOnClose = false;
        if (menu.Previewing()) renderer.ResetHistory();
        menu.Open(Page::Battle);
        input.ClearMouse();
        // A held confirmation key must not start a wave or pause on the next frame.
        input.startDown = KeyDown(window, GLFW_KEY_ENTER) || KeyDown(window, GLFW_KEY_KP_ENTER);
        input.pauseDown = KeyDown(window, GLFW_KEY_SPACE);
        input.escapeDown = KeyDown(window, GLFW_KEY_ESCAPE);
        input.resetDown = KeyDown(window, GLFW_KEY_R);
    };

    while (glfwWindowShouldClose(window) == GLFW_FALSE) {
        glfwPollEvents();
        preferences.Tick();
        const double now = glfwGetTime();
        const double realDeltaSeconds = now - previousTime;
        constexpr double kMaxFrameSeconds = 0.05;
        const float deltaSeconds = std::isfinite(realDeltaSeconds)
            ? static_cast<float>(std::clamp(realDeltaSeconds, 0.0, kMaxFrameSeconds)) : 0.0F;
        previousTime = now;
        int framebufferWidth = 0, framebufferHeight = 0;
        int windowWidth = 0, windowHeight = 0;
        glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);
        glfwGetWindowSize(window, &windowWidth, &windowHeight);
        if (framebufferWidth <= 0 || framebufferHeight <= 0 || windowWidth <= 0 || windowHeight <= 0 ||
            glfwGetWindowAttrib(window, GLFW_ICONIFIED)) {
            party.Update(realDeltaSeconds, true);
            audio.Pause(true);
            input.ClearMouse();
            glfwWaitEventsTimeout(0.1);
            continue;
        }
        const bool modal = preferences.Active() || guideOpen;
        if (JustPressed(KeyDown(window, GLFW_KEY_F6), musicDown) && !modal) audio.ToggleMusic();
        if (JustPressed(KeyDown(window, GLFW_KEY_F7), effectsDown) && !modal) audio.ToggleEffects();
        const bool quieter = JustPressed(KeyDown(window, GLFW_KEY_MINUS) || KeyDown(window, GLFW_KEY_KP_SUBTRACT), quieterDown);
        const bool louder = JustPressed(KeyDown(window, GLFW_KEY_EQUAL) || KeyDown(window, GLFW_KEY_KP_ADD), louderDown);
        if (!modal && (quieter || louder) && !editor.Active() && !renderDebug.WantsTextInput())
            audio.SetMusicVolume(audio.MusicVolume() + (louder ? 5 : -5));
        const bool toggleEditor = JustPressed(KeyDown(window, GLFW_KEY_F3), editorKey) && !modal;
        if (toggleEditor) {
            if (menu.Visible()) closeMenu();
            if (renderer.Gallery().Active()) {
                renderer.Gallery().SetActive(false);
                if (!galleryWasPaused) game.TogglePause();
                camera.ReturnToOverview();
                renderDebug.SetSuppressed(photoMode);
            }
            if (editor.Active()) {
                playDraft();
                if (!editor.Active()) continue;
            } else {
                enterEditor();
            }
        }
        if (JustPressed(KeyDown(window, GLFW_KEY_F10), galleryKey) && !modal && !renderDebug.WantsTextInput() &&
            !editor.Active()) {
            if (menu.Visible()) closeMenu();
            const bool activate = !renderer.Gallery().Active();
            renderer.Gallery().SetActive(activate);
            if (activate) {
                galleryWasPaused = game.IsPaused();
                if (!galleryWasPaused) game.TogglePause();
                camera.SetCinematicPose({0.0F, 7.4F, 8.2F}, {0.0F, 5.1F, 0.0F}, 0.0F);
                renderer.Gallery().SetAnimation(false);
                renderDebug.SetSuppressed(true);
            } else {
                if (!galleryWasPaused) game.TogglePause();
                camera.ReturnToOverview();
                renderDebug.SetSuppressed(photoMode);
            }
        }
        if (renderer.Gallery().Active()) {
            renderer.Gallery().Update(static_cast<float>(realDeltaSeconds));
        }
        if (JustPressed(KeyDown(window, GLFW_KEY_H), photoKey) && !modal && !editor.Active() &&
            !renderer.Gallery().Active() && !renderDebug.WantsTextInput()) {
            if (menu.Visible()) closeMenu();
            photoMode = !photoMode;
            renderDebug.SetSuppressed(photoMode);
            input.ClearMouse();
        }
        if (JustPressed(KeyDown(window, GLFW_KEY_F5), reloadKey) && !modal && !editor.Active()) reload();
        reloadErrorTime -= deltaSeconds;
        const bool debugToggled = JustPressed(KeyDown(window, GLFW_KEY_F1), input.debugDown) && !modal && !photoMode;
        if (debugToggled) {
            if (menu.Visible()) closeMenu();
            renderDebug.Toggle();
        }
        const bool cheatPressed = JustPressed(KeyDown(window, GLFW_KEY_F2), input.cheatDown);
        if (menu.Visible()) {
            cheatOpen = false;
            audio.Pause(menu.Current() == Page::Pause);
            audio.Update(game, deltaSeconds, false, false);
            input.ClearMouse();
            renderDebug.BeginFrame();
            camera.SetViewport(framebufferWidth, framebufferHeight);
            Camera view = camera;
            if (menu.Previewing()) {
                game.Update(deltaSeconds);
                menu.FramePreview(view, game, float(framebufferWidth) / float(framebufferHeight));
            }
            party.Update(realDeltaSeconds, true);
            const std::string menuTitle = std::string{"3D Tower Defense | "} +
                (preferences.Active() ? "游戏设置" : guideOpen ? "作战图鉴" :
                 menu.Current() == Page::Home ? "主菜单" : menu.Current() == Page::Stages ? "选择关卡" :
                 menu.Current() == Page::Pause ? "战斗暂停" : "战斗结算");
            if (title != menuTitle) {
                title = menuTitle;
                glfwSetWindowTitle(window, title.c_str());
            }
            gpuTimer.Poll();
            auto menuSettings = renderSettings;
            menuSettings.tileHeatmap = false;
            renderer.Draw(game, view, deployment, std::nullopt, MakeHudLayout(windowWidth, windowHeight, true),
                          {-1.0F,-1.0F}, windowWidth, windowHeight, {framebufferWidth,framebufferHeight},
                          false, party.Frame(), menuSettings, false, deltaSeconds, gpuTimer, true);
            CampaignMenu::Request request;
            if (preferences.Active()) {
                if (preferences.Draw()) renderer.ResetHistory();
            } else if (guideOpen) {
                if (guide.Draw(preview, renderer, game.SimTime())) guideOpen = false;
            } else {
                request = menu.Draw(game, levels, activeFile ? &*activeFile : nullptr,
                                    editor.HasPlaytestStash(), reloadErrorTime > 0.f ? reloadError : nullptr,
                                    audio.MusicEnabled(), audio.EffectsEnabled(), audio.MusicVolume());
            }
            if (request.musicPercent >= 0) audio.SetMusicVolume(request.musicPercent);
            renderDebug.EndFrame();
            gpuTimer.End();
            glfwSwapBuffers(window);
            if (JustPressed(KeyDown(window, GLFW_KEY_F4), input.levelDown) && !modal && !editor.HasPlaytestStash())
                request = {Action::Next};
            try {
                switch (request.action) {
                case Action::Settings: preferences.Open(); break;
                case Action::Guide: guideOpen = true; break;
                case Action::Music: audio.ToggleMusic(); break;
                case Action::Effects: audio.ToggleEffects(); break;
                case Action::Home:
                case Action::Stages:
                    if (!menu.Previewing()) restart();
                    resumeOnClose = false;
                    menu.Open(request.action == Action::Home ? Page::Home : Page::Stages);
                    break;
                case Action::Preview:
                    switchLevel(levels.at(request.index));
                    break;
                case Action::Next:
                    if (const auto index = NextBuiltinLevel(levels, activeFile ? activeFile->key : "")) {
                        switchLevel(levels.at(*index));
                        closeMenu();
                    }
                    break;
                case Action::Start:
                case Action::Retry:
                    restart();
                    closeMenu();
                    break;
                case Action::Resume:
                    closeMenu();
                    break;
                case Action::Editor:
                    closeMenu();
                    enterEditor();
                    break;
                case Action::Quit:
                    glfwSetWindowShouldClose(window, GLFW_TRUE);
                    break;
                case Action::None: break;
                }
            } catch (const std::exception& error) {
                reportReloadError("关卡加载失败，详情见控制台", error.what());
            }
            continue;
        }
        // Discard accumulated GLFW events if either ImGui frame owned the gesture.
        const bool classes8Ruleset = game.GetTowerRuleset() == Game::TowerRuleset::Classes8;
        const bool showBattleHud = classes8Ruleset && !editor.Active() && !photoMode &&
                                   !renderer.Gallery().Active();
        const bool cheatToggled = cheatPressed && showBattleHud && game.IsPlaying() && !renderDebug.WantsTextInput();
        if (!showBattleHud) cheatOpen = false;
        if (cheatToggled) cheatOpen = !cheatOpen;
        const bool previousMouseCapture = renderDebug.CapturesMouse() ||
                                          (showBattleHud && ImGui::GetIO().WantCaptureMouse);
        const bool previousKeyboardCapture = renderDebug.CapturesKeyboard();
        renderDebug.BeginFrame();
        const bool imguiMouseCapture = renderDebug.CapturesMouse() ||
                                       (showBattleHud && ImGui::GetIO().WantCaptureMouse);
        const bool mouseCaptured = debugToggled || cheatToggled || toggleEditor || previousMouseCapture || imguiMouseCapture;
        input.keyboardCaptured = debugToggled || toggleEditor || renderDebug.CapturesMouse() ||
                                 previousKeyboardCapture || renderDebug.CapturesKeyboard();
        if (renderer.Gallery().Active()) input.keyboardCaptured = true;
        if (mouseCaptured) {
            if (deployment.Locked() && !editor.Active() && !renderDebug.CapturesMouse()) {
                // 选向态光标移过底栏时仍阻止左键穿透，但保留右键取消，避免卡死在选向态
                input.scroll = 0.0;
                input.orbitDelta = glm::vec2{0.0F};
                input.leftClick.reset();
                input.middleDown = false;
            } else {
                input.ClearMouse();
            }
        }
        const bool wasInspecting = deployment.InspectedCell() || deployment.InspectedEnemy();
        std::optional<std::size_t> requestedLevel;
        bool editorButton = false;
        if (!editor.Active() && GamePressed(input, KeyDown(window, GLFW_KEY_F4), input.levelDown)) {
            requestedLevel = NextBuiltinLevel(levels, activeFile ? std::string_view{activeFile->key} : std::string_view{});
        }

        if (editor.Active()) {
            editor.Tick(deltaSeconds);
            if (editor.ShouldAutosave()) {
                try {
                    SaveAutosaveDraft(levelDir, editor.Draft());
                    hasAutosave = true;
                    editor.ClearSizeError();
                } catch (const LevelSizeError& error) {
                    editor.ReportSaveError(error.what(), true);
                } catch (const std::exception& error) {
                    editor.ShowToast(std::string{"自动备份失败，旧备份已保留："} + error.what(), true);
                }
            }
            input.keyboardCaptured = mouseCaptured || renderDebug.WantsTextInput();
            camera.SetViewport(framebufferWidth, framebufferHeight);
            UpdateCamera(window, input, camera, deltaSeconds, preferences);
            party.Update(realDeltaSeconds, true);
            audio.Pause(true);
            const bool control = KeyDown(window, GLFW_KEY_LEFT_CONTROL) || KeyDown(window, GLFW_KEY_RIGHT_CONTROL);
            const bool shift = KeyDown(window, GLFW_KEY_LEFT_SHIFT) || KeyDown(window, GLFW_KEY_RIGHT_SHIFT);
            const bool alt = KeyDown(window, GLFW_KEY_LEFT_ALT) || KeyDown(window, GLFW_KEY_RIGHT_ALT);
            const bool typing = renderDebug.WantsTextInput();
            if (JustPressed(control && KeyDown(window, GLFW_KEY_S), saveKey) && !typing) editor.RequestQuickSave();
            if (JustPressed(control && KeyDown(window, GLFW_KEY_Z), undoKey) && !typing) editor.Undo();
            if (JustPressed(control && KeyDown(window, GLFW_KEY_Y), redoKey) && !typing) editor.Redo();
            if (JustPressed(control && KeyDown(window, GLFW_KEY_C), copyKey) && !typing) editor.CopySelection();
            if (JustPressed(control && KeyDown(window, GLFW_KEY_V), pasteKey) && !typing) editor.PasteClipboard();
            if (!typing && !control && !shift && !alt) {
                for (int i = 0; i < 7; ++i) {
                    if (JustPressed(KeyDown(window, GLFW_KEY_1 + i), categoryKeys[i])) {
                        editor.HandleCategoryKey(i + 1);
                    }
                }
            }
            if (!typing && !control && !alt) {
                const bool bracketDown = JustPressed(KeyDown(window, GLFW_KEY_LEFT_BRACKET), bracketLeftKey);
                const bool pageDownPressed = JustPressed(KeyDown(window, GLFW_KEY_PAGE_DOWN), pageDownKey);
                const bool bracketUp = JustPressed(KeyDown(window, GLFW_KEY_RIGHT_BRACKET), bracketRightKey);
                const bool pageUpPressed = JustPressed(KeyDown(window, GLFW_KEY_PAGE_UP), pageUpKey);
                if (bracketDown || pageDownPressed) editor.HandleHeightNudge(-1);
                if (bracketUp || pageUpPressed) editor.HandleHeightNudge(1);
            }
            if (JustPressed(KeyDown(window, GLFW_KEY_R) || KeyDown(window, GLFW_KEY_G), rotateKey) && !typing) {
                editor.HandleRotateKey();
            }
            if (JustPressed(KeyDown(window, GLFW_KEY_F4), input.levelDown) && !typing) {
                if (const auto next = NextBuiltinLevel(levels, editor.SelectedKey())) {
                    editor.RequestSwitchLevel(*next);
                }
            }
            if (JustPressed(KeyDown(window, GLFW_KEY_X), input.retreatDown) &&
                !typing && !control && !shift && !alt) {
                editor.DeleteSelectedObjects();
            }
            if (std::exchange(input.rightClick, false) && !mouseCaptured) {
                editor.HandleRightClick();
            }
            const bool cancel = JustPressed(KeyDown(window, GLFW_KEY_ESCAPE), input.escapeDown) && !typing;
            if (cancel) {
                editor.HandleEscape();
            }
            const auto brushAt = [&](glm::vec2 point) -> std::optional<TileCoord> {
                if (mouseCaptured || input.rightDown || input.middleDown ||
                    point.x < 0.0F || point.x >= windowWidth || point.y < 0.0F || point.y >= windowHeight) {
                    return std::nullopt;
                }
                const auto ray = BuildRayFromScreen(camera, point.x, point.y, windowWidth, windowHeight,
                                                    framebufferWidth, framebufferHeight);
                return PickTile(ray, editor.Draft().grid, true);
            };
            const bool leftDown = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
            const auto click = std::exchange(input.leftClick, std::nullopt);
            if (click) {
                if (alt) {
                    suppressPaintUntilRelease = true;
                    editor.HandleEyedropper(brushAt(*click));
                } else {
                    editor.UpdatePointer(true, brushAt(*click), shift);
                }
            }
            if (suppressPaintUntilRelease) {
                editor.UpdatePointer(false, brushAt(input.cursor), shift);
                if (!leftDown) suppressPaintUntilRelease = false;
            } else {
                editor.UpdatePointer(leftDown, brushAt(input.cursor), shift);
            }
            auto refresh = editor.RefreshPreview();
            const auto actions = editor.DrawPanel(levels, hasAutosave);
            if (actions.restoreAutosave) {
                if (auto recovered = LoadAutosaveDraft(levelDir)) {
                    const std::string key = recovered->config.customId;
                    if (editor.Load(std::move(*recovered), key, false, true))
                        editor.ShowToast("已恢复上次未保存草稿（按 Ctrl+S 保存）", false, 3.0F);
                } else {
                    editor.ShowToast("自动草稿文件损坏或已丢失，未删除备份", true, 3.0F);
                }
            }
            if (actions.dismissAutosave) {
                ClearAutosaveDraft(levelDir);
                hasAutosave = false;
                editor.ShowToast("已清理旧自动草稿", false, 2.0F);
            }
            if (actions.copyActive) {
                openEditorDraft();
            }
            const auto loadEditorIndex = [&](std::size_t idx) {
                if (idx >= levels.size()) return;
                try {
                    std::optional<std::string> source;
                    const auto& file = levels[idx];
                    editor.Load(loadLevel(file, source), file.key, file.readOnly, false);
                } catch (const std::exception& error) {
                    editor.SetMessage(error.what(), true);
                }
            };
            if (actions.load) {
                loadEditorIndex(*actions.load);
            }
            if (actions.rename) {
                try {
                    auto updated = editor.Draft();
                    updated.config.displayName = actions.rename->newDisplayName;
                    updated.config.name = actions.rename->newDisplayName;
                    const auto newKey = RenameCustomLevel(levelDir, actions.rename->oldPath, updated, actions.rename->newKey);
                    ClearAutosaveDraft(levelDir);
                    hasAutosave = false;
                    levels = DiscoverLevelFiles(levelDir);
                    editor.MarkSaved(newKey, actions.rename->newDisplayName);
                    const auto found = std::find_if(levels.begin(), levels.end(),
                        [&](const LevelFile& f) { return f.key == newKey; });
                    if (found != levels.end() && activeFile && activeFile->path == actions.rename->oldPath) {
                        activeFile = *found;
                    }
                    editor.ShowToast("已重命名为：" + actions.rename->newDisplayName, false, 3.0F);
                } catch (const std::exception& error) {
                    editor.SetMessage(std::string{"重命名失败："} + error.what(), true);
                }
            }
            if (actions.deletePath) {
                if (DeleteCustomLevel(levelDir, *actions.deletePath)) {
                    levels = DiscoverLevelFiles(levelDir);
                    loadEditorIndex(0U);
                    editor.ShowToast("已删除自制关卡", false, 2.6F);
                } else {
                    editor.SetMessage("删除失败：无法删除受保护或不存在的文件", true);
                }
            }
            refresh = std::max(refresh, editor.RefreshPreview());
            if (refresh == LevelEditor::Refresh::Full) {
                renderer.RebuildForLevel(editor.Preview());
                const MapGrid& editGrid = editor.Preview().Grid();
                glm::vec3 editMin = editGrid.Min();
                editMin.y = MapGrid::kBaseHeight;
                camera.SetBounds(editMin, editGrid.Max() + glm::vec3{0.0F, 0.8F, 0.0F});
                const glm::ivec2 curSize{editGrid.CellsX(), editGrid.CellsZ()};
                if (curSize != lastEditorGridSize) {
                    lastEditorGridSize = curSize;
                    camera.ReturnToOverview();
                }
            }
            else if (refresh == LevelEditor::Refresh::Geometry) renderer.RefreshLevelGeometry(editor.Preview().Grid());

            auto previewSettings = renderSettings;
            applyAtmosphere(previewSettings, editor.Preview().Level().defaultAtmosphere);
            const auto hud = MakeHudLayout(windowWidth, windowHeight, game.GetTowerRuleset() == Game::TowerRuleset::Classes8);
            const std::string editorTitle = "3D Tower Defense | 自制关卡工作台 (F3) - " +
                                            editor.Draft().config.EffectiveDisplayName() +
                                            (editor.IsDirty() ? " *" : "");
            if (title != editorTitle) {
                title = editorTitle;
                glfwSetWindowTitle(window, title.c_str());
            }
            gpuTimer.Poll();
            renderer.Draw(editor.Preview(), camera, deployment, std::nullopt, hud, {-1.0F, -1.0F},
                          windowWidth, windowHeight, {framebufferWidth, framebufferHeight}, false, {},
                          previewSettings, false, 0.0F, gpuTimer, false, &editor.View());
            const glm::mat4 camView = camera.View();
            renderDebug.Draw(renderSettings, renderer.Pipeline(), gpuTimer, renderer.Shadows(), renderer.SpotShadows(),
                             renderer.Pbr(), renderer.ActiveLightCount(), renderer.ActiveParticleCount(),
                             renderer.ActiveDecalCount(), renderer.GpuDrivenStatsNow(renderSettings),
                             &renderer.HiZ(), renderer.Voxels(), renderer.CloudShadowPreview(), renderer.ActiveLtcLights(),
                             renderer.ActiveVfxParticles(), renderer.ActiveVfxEffects(), cinematic, cinematicControls,
                             levels, editor.SelectedKey(), editor.Draft().config.EffectiveDisplayName().c_str(),
                             requestedLevel, editorButton, nullptr, nullptr, 0.0F,
                             &camView, editor.LeftDrawerWidth(), nullptr,
                             editor.ToastText(), editor.ToastOpacity(), editor.ToastIsError(),
                             editor.EditorGizmoBottomInset());
            gpuTimer.End();
            glfwSwapBuffers(window);
            if (actions.save != LevelEditor::SaveAction::None) {
                try {
                    const auto key = SaveCustomLevel(levelDir, editor.Draft(), editor.Filename());
                    ClearAutosaveDraft(levelDir);
                    hasAutosave = false;
                    levels = DiscoverLevelFiles(levelDir);
                    const auto saved = std::find_if(levels.begin(), levels.end(), [&](const LevelFile& file) { return file.key == key; });
                    if (saved == levels.end()) throw std::runtime_error("The saved level could not be loaded.");
                    editor.MarkSaved(key, editor.Draft().config.EffectiveDisplayName());
                    if (actions.loadAfterSave) {
                        loadEditorIndex(*actions.loadAfterSave);
                    } else if (actions.exitAfterSave) {
                        std::optional<std::string> source;
                        auto level = loadLevel(*saved, source);
                        applyLevel(std::move(level), std::move(source));
                        leaveEditor();
                        activeFile = *saved;
                        applyAtmosphere(renderSettings, game.Level().defaultAtmosphere);
                    } else if (actions.save == LevelEditor::SaveAction::SaveAndPlay) {
                        playDraft();
                    }
                } catch (const LevelSizeError& error) {
                    editor.ReportSaveError(error.what(), false);
                } catch (const std::exception& error) {
                    editor.SetMessage(std::string{"保存失败："} + error.what(), true);
                }
            } else if (actions.exitToGame) {
                leaveEditor();
                glm::vec3 gameMin = game.Grid().Min();
                gameMin.y = MapGrid::kBaseHeight;
                camera.SetBounds(gameMin, game.Grid().Max() + glm::vec3{0.0F, 0.8F, 0.0F},
                                 game.Level().defaultAtmosphere.preset == AtmospherePreset::ClearDaylight);
                renderer.RebuildForLevel(game);
            } else if (actions.play || editorButton) {
                playDraft();
            }
            continue;
        }
        const bool toggleCinematic = GamePressed(input, KeyDown(window, GLFW_KEY_F9), input.cinematicDown);
        if (std::exchange(cinematicControls.toggleRequested, false) || toggleCinematic) cinematic.Toggle(camera);
        const bool escapePressed = GamePressed(input, KeyDown(window, GLFW_KEY_ESCAPE), input.escapeDown);
        if (escapePressed && cheatOpen) {
            cheatOpen = false;
            input.ClearMouse();
        } else if (escapePressed) {
            if (!cinematic.Stop(camera) && deployment.Stage() == DeploymentStage::Idle &&
                !renderer.Gallery().Active()) {
                photoMode = false;
                renderDebug.SetSuppressed(false);
                resumeOnClose = game.IsPlaying() && !game.IsPaused();
                if (resumeOnClose) game.TogglePause();
                menu.Open(game.IsPlaying() ? Page::Pause : Page::Results);
                input.keyboardCaptured = true;
                input.ClearMouse();
            }
            deployment.Cancel();
            deployHasAimed = false;
            input.leftClick.reset();
            noticeTime = 0.0F;
        }
        if (std::exchange(input.rightClick, false)) {
            deployment.Back();
            deployHasAimed = false;
            input.leftClick.reset();
            noticeTime = 0.0F;
        }

        camera.SetViewport(framebufferWidth, framebufferHeight);
        const bool manualCamera = input.orbitDelta != glm::vec2(0) || input.scroll != 0.0 ||
            (!input.keyboardCaptured && (KeyDown(window, GLFW_KEY_W) || KeyDown(window, GLFW_KEY_A) ||
                                         KeyDown(window, GLFW_KEY_S) || KeyDown(window, GLFW_KEY_D) ||
                                         KeyDown(window, GLFW_KEY_Q) || KeyDown(window, GLFW_KEY_E)));
        if (manualCamera) cinematic.Stop(camera);
        UpdateCamera(window, input, camera, deltaSeconds, preferences);
        if (GamePressed(input, KeyDown(window, GLFW_KEY_F), input.overviewDown)) {
            cinematic.Stop(camera);
            if (deployment.InspectedCell() || deployment.InspectedEnemy()) {
                deployment.Cancel();
            }
            camera.ReturnToOverview();
        }

        noticeTime -= deltaSeconds;
        if (GamePressed(input, KeyDown(window, GLFW_KEY_R), input.resetDown)) {
            restart();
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
        if (GamePressed(input, KeyDown(window, GLFW_KEY_V) || KeyDown(window, GLFW_KEY_TAB), input.fieldOverlayDown)) {
            showFields = !showFields;
        }
        if (GamePressed(input, KeyDown(window, GLFW_KEY_T), input.speedDown)) {
            game.ToggleSpeed();
        }
        if (GamePressed(input, KeyDown(window, GLFW_KEY_L), input.lighteningDown)) {
            game.ToggleDemoLightening();
        }
        game.Update(deltaSeconds);
        audio.Pause(game.IsPaused());
        audio.Update(game, deltaSeconds, party.Frame().hasAudio, true);
        cinematic.Update(camera, deltaSeconds, game.IsPaused(), cinematicControls,
                         game.CurrentLevel());
        deployment.ValidateInspection(game);
        if (MatchEnded(game) && (deployment.Preset() || deployment.Class() ||
                                 deployment.Stage() == DeploymentStage::BoxHover ||
                                 deployment.Stage() == DeploymentStage::PadHover)) {
            deployment.Cancel();
            deployHasAimed = false;
        }
        if (!deployment.Locked()) {
            deployHasAimed = false;
        }

        const auto inside = [windowWidth, windowHeight](glm::vec2 point) {
            return point.x >= 0.0F && point.x < windowWidth &&
                   point.y >= 0.0F && point.y < windowHeight;
        };
        const auto rayAt = [&](glm::vec2 point) {
            return BuildRayFromScreen(camera, point.x, point.y, windowWidth, windowHeight,
                                      framebufferWidth, framebufferHeight);
        };
        const auto facingAt = [&](const TowerPlacement& locked, glm::vec2 point, bool* inDeadZone = nullptr) {
            return FacingAtCursor(camera.Projection() * camera.View(), game.TowerBase(locked.cell),
                                  grid.TileSize(), point, windowWidth, windowHeight, locked.facing, inDeadZone);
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
        const auto castSkill = [&](TileCoord cell) {
            notice = game.TryActivateSkillM1(cell) ? "技能释放" : "技能未就绪";
            noticeTime = 2.4F;
        };
        const auto switchMode = [&](const Game::Tower& tower) {
            const auto next = td::NextTowerMode(tower.cls, tower.combat.mode);
            notice = game.TrySwitchTowerModeM1(tower.placement.cell, next) ? "模式切换" : "当前无法切换模式";
            noticeTime = 2.4F;
        };
        const bool castPressed = GamePressed(input, KeyDown(window, GLFW_KEY_Z), input.skillDown);
        const bool switchPressed = GamePressed(input, KeyDown(window, GLFW_KEY_C), input.modeDown);
        // 8 职业：数字键 1-8 选卡（按 kHudClassOrder 排序）；战术卡和快捷键共用操作入口。
        if (classes8Ruleset) {
            for (std::size_t i = 0; i < kHudClassOrder.size(); ++i) {
                if (GamePressed(input, KeyDown(window, GLFW_KEY_1 + static_cast<int>(i)),
                                input.classKeys[i])) {
                    deployHasAimed = false;
                    const auto result = deployment.SelectClass(game, kHudClassOrder[i]);
                    notice = PlacementMessage(result);
                    noticeTime = result == Game::Placement::Allowed ? 0.0F : 2.4F;
                }
            }
            const auto inspectedCell = deployment.InspectedCell();
            const Game::Tower* inspectedTower = inspectedCell ? game.FindTower(*inspectedCell) : nullptr;
            if (inspectedTower != nullptr && inspectedTower->m1Combat) {
                if (castPressed && !photoMode) castSkill(*inspectedCell);
                if (switchPressed && !photoMode) switchMode(*inspectedTower);
            }
        }
        const HudLayout hud = MakeHudLayout(windowWidth, windowHeight, classes8Ruleset);
        const auto onPanel = [&](glm::vec2 point) {
            const auto stage = deployment.Stage();
            if (classes8Ruleset && stage == DeploymentStage::InspectingTower) {
                return false; // 8 职业详情面板已迁入 BattleHud (ImGui)
            }
            const bool hasPanel = stage != DeploymentStage::Idle &&
                (!deployment.Class() || stage == DeploymentStage::InspectingTower);
            return hasPanel && hud.panel.Contains(point);
        };
        const auto onLegacyHud = [&](glm::vec2 point) {
            if (classes8Ruleset) return onPanel(point);
            return hud.HitCard(point).has_value() || hud.box.Contains(point) ||
                   hud.pad.Contains(point) || hud.cost.Contains(point) || onPanel(point);
        };
        const bool cameraDrag = input.rightDown || input.middleDown;
        std::optional<TileCoord> hovered;

        // 纯两段点击部署：选向期间移动鼠标仅实时旋转虚影与朝向格阵，绝不因松开左键或移动而自动落塔。
        if (!photoMode && !renderer.Gallery().Active() && !cameraDrag && inside(input.cursor)) {
            if (const auto locked = deployment.Locked()) {
                if (!renderDebug.CapturesMouse() && !(cheatOpen && mouseCaptured)) {
                    bool inDeadZone = false;
                    if (const auto facing = facingAt(*locked, input.cursor, &inDeadZone); facing && !inDeadZone) {
                        deployment.Aim(*facing);
                        deployHasAimed = true;
                    }
                }
            } else if (!mouseCaptured && !onLegacyHud(input.cursor) &&
                       (deployment.Preset() || deployment.Class() ||
                        deployment.Stage() == DeploymentStage::BoxHover ||
                        deployment.Stage() == DeploymentStage::PadHover)) {
                hovered = (deployment.Preset() || deployment.Class())
                    ? towerTileAt(input.cursor) : PickTile(rayAt(input.cursor), grid);
            }
        }

        const auto click = std::exchange(input.leftClick, std::nullopt);
        if (!photoMode && !renderer.Gallery().Active() && !mouseCaptured &&
            click && !cameraDrag && inside(*click)) {
            if (!classes8Ruleset && hud.HitCard(*click)) {
                const auto result = deployment.Select(game, *hud.HitCard(*click));
                notice = PlacementMessage(result);
                noticeTime = result == Game::Placement::Allowed ? 0.0F : 2.4F;
            } else if (!classes8Ruleset && hud.box.Contains(*click)) {
                const auto result = deployment.SelectBox(game);
                notice = PlacementMessage(result);
                noticeTime = result == Game::Placement::Allowed ? 0.0F : 2.4F;
            } else if (!classes8Ruleset && hud.pad.Contains(*click)) {
                const auto result = deployment.SelectPad(game);
                notice = PlacementMessage(result);
                noticeTime = result == Game::Placement::Allowed ? 0.0F : 2.4F;
            } else if (onPanel(*click) || (!classes8Ruleset && hud.cost.Contains(*click))) {
                const auto cell = deployment.InspectedCell();
                if (cell && hud.retreat.Contains(*click)) {
                    retreat();
                }
            } else if (const auto locked = deployment.Locked()) {
                // 第 2 次左键按下：仅在死区外或已明确选出朝向时确认放置，中心死区未选向时不误放
                bool inDeadZone = false;
                const auto facing = facingAt(*locked, *click, &inDeadZone);
                if (inDeadZone && !deployHasAimed) {
                    notice = "Move cursor outward to pick a facing | RMB / Esc cancel";
                    noticeTime = 1.6F;
                } else if (facing) {
                    if (!inDeadZone) {
                        deployment.Aim(*facing);
                    }
                    const auto result = deployment.Confirm(game);
                    deployHasAimed = false;
                    notice = PlacementMessage(result);
                    noticeTime = 2.4F;
                } else {
                    notice = "Bring the selected tile into view | F for overview";
                    noticeTime = 2.4F;
                }
            } else if (deployment.Preset() || deployment.Class()) {
                // 第 1 次左键按下：仅锁定虚影位置进入选向态，当帧绝不触发 Confirm
                const auto clickedTile = towerTileAt(*click);
                const auto result = clickedTile ? deployment.Lock(game, *clickedTile)
                                                : Game::Placement::OutsideMap;
                if (result == Game::Placement::Allowed) {
                    deployHasAimed = false;
                }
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

        if (showBattleHud) {
            if (cheatOpen && game.IsPlaying()) {
                switch (battleHud.DrawCheatConsole(game, cheatOpen)) {
                case BattleHud::CheatAction::AddCost: game.CheatAddCost(); break;
                case BattleHud::CheatAction::FillSp: game.CheatFillSp(); break;
                case BattleHud::CheatAction::RestoreBaseHealth: game.CheatRestoreBaseHealth(); break;
                case BattleHud::CheatAction::None: break;
                }
            }
            const auto hudActions = battleHud.Draw(game, deployment, windowWidth, windowHeight, false);
            if (hudActions.hoveredAny) {
                hovered.reset();
            }
            if (hudActions.selectClass) {
                deployHasAimed = false;
                const auto result = deployment.SelectClass(game, *hudActions.selectClass);
                notice = PlacementMessage(result);
                noticeTime = result == Game::Placement::Allowed ? 0.0F : 2.4F;
            } else if (hudActions.selectBox) {
                deployHasAimed = false;
                const auto result = deployment.SelectBox(game);
                notice = PlacementMessage(result);
                noticeTime = result == Game::Placement::Allowed ? 0.0F : 2.4F;
            } else if (hudActions.selectPad) {
                deployHasAimed = false;
                const auto result = deployment.SelectPad(game);
                notice = PlacementMessage(result);
                noticeTime = result == Game::Placement::Allowed ? 0.0F : 2.4F;
            }
            if (const auto inspectedCell = deployment.InspectedCell()) {
                if (const Game::Tower* inspectedTower = game.FindTower(*inspectedCell);
                    inspectedTower && inspectedTower->m1Combat) {
                    if (hudActions.switchMode) switchMode(*inspectedTower);
                    if (hudActions.activateSkill) castSkill(*inspectedCell);
                    if (hudActions.retreat) retreat();
                }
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

        editor.Tick(deltaSeconds);
        const std::string levelLabel = (activeFile && activeFile->readOnly
            ? "第 " + std::to_string(activeFile->builtinNumber) + " 关  "
            : std::string{}) + game.Level().EffectiveDisplayName();
        auto frameSettings = renderSettings;
        const char* photoLabel = nullptr;
        if (renderer.Gallery().Active()) frameSettings.tileHeatmap = false;
        else if (photoMode) photoLabel = renderDebug.ApplyPhotoControls(frameSettings, renderer.HasShallowWater());
        UpdateTitle(window, game, deployment, levelLabel, noticeTime > 0.0F ? notice : nullptr, showFields,
                    party.Frame().Status(), photoLabel, title);
        gpuTimer.Poll();
        renderer.Draw(game, camera, deployment, hovered, hud, mouseCaptured ? glm::vec2{-1.0F} : input.cursor,
                      windowWidth, windowHeight, {framebufferWidth, framebufferHeight}, showFields,
                      party.Frame(), frameSettings, renderDebug.ShowsPreviews(),
                      deltaSeconds, gpuTimer, photoMode || renderer.Gallery().Active());
        if (renderer.Gallery().Active()) {
            renderer.Gallery().DrawUI();
        }
        if (!photoMode && !renderer.Gallery().Active() && game.Boss().phase > 0)
            DrawBossHud(game, camera, windowWidth, windowHeight);
        bool returnToEditorButton = false;
        const glm::mat4 camView = camera.View();
        renderDebug.Draw(renderSettings, renderer.Pipeline(), gpuTimer, renderer.Shadows(),
                         renderer.SpotShadows(), renderer.Pbr(),
                         renderer.ActiveLightCount(), renderer.ActiveParticleCount(),
                         renderer.ActiveDecalCount(), renderer.GpuDrivenStatsNow(renderSettings),
                         &renderer.HiZ(), renderer.Voxels(), renderer.CloudShadowPreview(), renderer.ActiveLtcLights(),
                         renderer.ActiveVfxParticles(), renderer.ActiveVfxEffects(), cinematic, cinematicControls,
                         levels, activeFile ? std::string_view{activeFile->key} : std::string_view{},
                         levelLabel.c_str(), requestedLevel, editorButton, &renderer.Portals(),
                         reloadError, std::clamp(reloadErrorTime, 0.0F, 1.0F),
                         &camView, 0.0F, &returnToEditorButton,
                         editor.ToastText(), editor.ToastOpacity(), editor.ToastIsError());
        if (requestedLevel && (!activeFile || levels[*requestedLevel].key != activeFile->key)) {
            if (editor.IsPlaytestStashDirty()) {
                enterEditor();
                editor.RequestSwitchLevel(*requestedLevel);
            } else {
                editor.DiscardPlaytestStash();
                renderDebug.SetPlaytestActive(false);
                try {
                    switchLevel(levels[*requestedLevel]);
                } catch (const std::exception& error) {
                    reportReloadError("关卡加载失败，详情见控制台", error.what());
                }
            }
        }
        if (editorButton || returnToEditorButton) enterEditor();
        if (MatchEnded(game) && !editor.Active() && !renderer.Gallery().Active() && !photoMode) {
            cinematic.Stop(camera);
            deployment.Cancel();
            party.Reset();
            menu.Open(Page::Results);
        }
        gpuTimer.End();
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
    if (GetEnvironmentVariableA("TD_DEATH_GHOST_VISUAL", nullptr, 0) > 0) SetProcessDPIAware();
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
        int glErrors = 0;
        glDebugMessageCallback(ReportGlError, &glErrors);
#endif
        std::cout << "OpenGL: " << glGetString(GL_VERSION) << '\n'
                  << "Renderer: " << glGetString(GL_RENDERER) << '\n';
        try {
            Run(window);
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            result = 1;
        }
#ifndef NDEBUG
        glDebugMessageCallback(nullptr, nullptr);
        std::cout << "TOTAL_GL_ERRORS = " << glErrors << '\n';
        if (glErrors != 0) result = 1;
#endif
    }

    glfwDestroyWindow(window);
    glfwTerminate();
    return result;
}
