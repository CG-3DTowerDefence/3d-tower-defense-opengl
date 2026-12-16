#pragma once

#include <glm/glm.hpp>

// Orbit camera with a bounded manual view and an automatic overview.
class Camera {
public:
    enum class Mode { Overview, Focusing, Focused, Returning, Manual };

    void SetViewport(int width, int height);
    void SetBounds(const glm::vec3& min, const glm::vec3& max, bool orbital = false);
    void FocusOn(const glm::vec3& target);
    void ReturnToOverview();
    void HoldView() { if (m_mode != Mode::Overview) m_mode = Mode::Manual; }
    void Update(float deltaSeconds);

    // Pan takes local right/forward axes and elapsed seconds. Orbit takes pixels.
    void Pan(float right, float forward, float deltaSeconds);
    void Zoom(float amount);
    void Orbit(float deltaX, float deltaY);
    void SetCinematicPose(const glm::vec3& eye, const glm::vec3& target, float focus);
    void EndCinematicPose() { m_cinematicFocus = 0.0F; }

    Mode GetMode() const { return m_mode; }
    bool IsAnimating() const {
        return m_mode == Mode::Focusing || m_mode == Mode::Returning;
    }
    glm::vec3 Target() const { return m_pose.target; }
    float FocusDistance() const;
    float FocusWeight() const;

    glm::mat4 View() const;
    glm::mat4 Projection() const;
    glm::vec3 Position() const;

private:
    struct Pose {
        glm::vec3 target{0.0F};
        float distance = 40.0F;
        float yaw = 0.0F;
        float pitch = 60.0F;
    };

    static glm::vec3 BackDirection(const Pose& pose);
    float FitDistance() const;
    Pose OverviewPose() const;

    bool m_orbital = false;
    Mode m_mode = Mode::Overview;
    Pose m_pose;
    Pose m_startPose;
    Pose m_endPose;
    glm::vec3 m_boundsMin{-8.0F, 0.0F, -4.0F};
    glm::vec3 m_boundsMax{8.0F, 0.0F, 4.0F};
    float m_aspect = 16.0F / 9.0F;
    float m_elapsed = 0.0F;
    glm::vec3 m_focusAnchor{0.0F};
    float m_startFocusWeight = 0.0F;
    float m_cinematicFocus = 0.0F;
};
