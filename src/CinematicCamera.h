#pragma once

#include "Camera.h"
#include "LevelMap.h"

struct CinematicControls {
    bool toggleRequested = false;
    bool continuePaused = false;
    float speed = 1.0F;
};

class CinematicCamera {
public:
    void Toggle(Camera& camera);
    bool Stop(Camera& camera);
    void Update(Camera& camera, float dt, bool paused, const CinematicControls& controls,
                LevelId level = LevelId::Classic);
    bool Active() const { return m_active; }
    float Progress() const { return m_elapsed / kLength; }

private:
    static constexpr float kLength = 23.0F;
    bool m_active = false;
    float m_elapsed = 0.0F;
    float m_enter = 0.0F;
    glm::vec3 m_startEye{0};
    glm::vec3 m_startLook{0};
};
