#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "Camera.h"
#include "Deployment.h"
#include "Game.h"
#include "PartyMode.h"
#include "Picking.h"
#include "RenderDebugPanel.h"
#include "SceneRenderer.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <exception>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <utility>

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
    bool debugDown = false;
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
    Game game;
    Deployment deployment;
    const MapGrid& grid = game.Grid();
    Camera camera;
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
    PartyMode party(shaderDir.parent_path() / "audio");
    SceneRenderer renderer(shaderDir, hdr, grid);
    GpuTimer gpuTimer;
    RenderSettings renderSettings;
    Input input;
    InputCallbacks inputCallbacks(window, input);
    // Install the ImGui callbacks after the game callbacks so its GLFW backend can chain them.
    RenderDebugPanel renderDebug(window);

    std::cout << "WASD move | Q/E or wheel zoom | RMB/MMB drag rotate | F overview\n"
                 "LMB card, tile, then direction | RMB click backs up | Esc cancels or exits\n"
                 "Space start/pause/resume | Enter start | T speed | R restart | L lighten weight 2 | F8 party mode\n"
                 "Click a placed tower or box to inspect it | X/Delete retreat | F1 rendering debug\n"
                 "0 automatic | 1 normal | 2 rise | 3 ebb | 4 darkness | 5 freeze | 6 storm | V routes/wind\n";
    std::string title;
    const char* notice = nullptr;
    float noticeTime = 0.0F;
    std::optional<TileCoord> cameraSelection;
    bool showFields = false;
    double previousTime = glfwGetTime();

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
        if (GamePressed(input, KeyDown(window, GLFW_KEY_ESCAPE), input.escapeDown)) {
            if (deployment.Stage() == DeploymentStage::Idle) {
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
        UpdateCamera(window, input, camera, deltaSeconds);
        if (GamePressed(input, KeyDown(window, GLFW_KEY_F), input.overviewDown)) {
            if (deployment.InspectedCell() || deployment.InspectedEnemy()) {
                deployment.Cancel();
            }
            camera.ReturnToOverview();
        }

        noticeTime -= deltaSeconds;
        if (GamePressed(input, KeyDown(window, GLFW_KEY_R), input.resetDown)) {
            game.Reset();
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
        game.Update(deltaSeconds);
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
            camera.FocusOn(game.TowerBase(*selected) + glm::vec3{0.0F, 0.42F, 0.0F});
        } else if (wasInspecting && !deployment.InspectedCell() && !deployment.InspectedEnemy()) {
            camera.ReturnToOverview();
        }
        cameraSelection = selected;

        UpdateTitle(window, game, deployment, noticeTime > 0.0F ? notice : nullptr, showFields,
                    party.Frame().Status(), title);
        gpuTimer.Poll();
        renderer.Draw(game, camera, deployment, hovered, hud, mouseCaptured ? glm::vec2{-1.0F} : input.cursor,
                      windowWidth, windowHeight, {framebufferWidth, framebufferHeight}, showFields,
                      party.Frame(), renderSettings, renderDebug.ShowsPreviews(), deltaSeconds, gpuTimer);
        renderDebug.Draw(renderSettings, renderer.Pipeline(), gpuTimer, renderer.Shadows(), renderer.Pbr(),
                         renderer.ActiveLightCount());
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
