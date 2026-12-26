#pragma once

#include <memory>

class BattleAudio;
struct GLFWwindow;
struct RenderSettings;

// The game owns the render/audio objects. Destroy this before the GLFW window.
class GameSettings {
public:
    GameSettings(GLFWwindow* window, RenderSettings& render, BattleAudio& audio);
    ~GameSettings();

    void Tick(); // After polling events and before reading framebuffer dimensions.
    void Open();
    bool Active() const;
    bool Draw(); // Returns true if the renderer's temporal history needs a reset.

    float OrbitSpeed() const;
    float PanSpeed() const;
    float ZoomSpeed() const;

private:
    struct State;
    std::unique_ptr<State> m_state;
};
