#pragma once

#include <glm/vec2.hpp>

class Game;

// Lifecycle only. Before a frame uses a new positive render size, dispatch
// OnResize first. A level change dispatches OnResetHistory before
// OnLevelRebuilt. Restart and camera jumps dispatch OnResetHistory alone.
// SceneRenderer owns the modules and the explicit render-pass order.
class IRenderModule {
public:
    virtual ~IRenderModule() = default;
    virtual const char* Name() const = 0;
    virtual void OnResize(glm::ivec2) {}
    virtual void OnResetHistory() {}
    virtual void OnLevelRebuilt(const Game&) {}
};
