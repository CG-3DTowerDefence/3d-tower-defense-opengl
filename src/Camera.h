#pragma once

#include <glm/glm.hpp>

// 固定朝向的俯视相机。
// 俯仰角、偏航角和 FOV 在实现里写死；姿态只由 target 和 distance 决定。
// 支持两种稳定姿态（全景、聚焦某个格子）和它们之间的平滑过渡。
class Camera {
public:
    enum class Mode {
        Overview,   // 全景，整张地图可见
        Focusing,   // 正在推近
        Focused,    // 已聚焦到某个格子
        Returning,  // 正在退回全景
    };

    // 输入：帧缓冲像素尺寸。宽高比会用于投影矩阵和全景距离计算。
    void SetViewport(int width, int height);

    // 输入：需要完整显示的世界空间 AABB。
    void SetBounds(const glm::vec3& min, const glm::vec3& max);

    // 从当前姿态平滑推近到 target；推近距离由实现里的 kFocusDistance 决定。
    void FocusOn(const glm::vec3& target);

    // 从当前姿态平滑退回全景。已经在全景或正在退回时不做任何事。
    void ReturnToOverview();

    // 聚焦状态下平移观察目标（用于拖动放置时把视角移到地图边缘）。
    // 只在 Focusing / Focused 状态生效，目标会被限制在地图包围盒内。
    void MoveFocusTarget(const glm::vec3& delta);

    // 输入：本帧时长（秒）。推进过渡动画。
    void Update(float deltaSeconds);

    Mode GetMode() const { return m_mode; }
    bool IsAnimating() const {
        return m_mode == Mode::Focusing || m_mode == Mode::Returning;
    }

    glm::mat4 View() const;
    glm::mat4 Projection() const;
    glm::vec3 Position() const;

private:
    struct Pose {
        glm::vec3 target{0.0F};
        float distance = 40.0F;
    };

    glm::vec3 BackDirection() const;
    float FitDistance() const;
    Pose OverviewPose() const;

    Mode m_mode = Mode::Overview;
    Pose m_pose;
    Pose m_startPose;
    Pose m_endPose;
    glm::vec3 m_boundsMin{-8.0F, 0.0F, -4.0F};
    glm::vec3 m_boundsMax{8.0F, 0.0F, 4.0F};
    float m_aspect = 16.0F / 9.0F;
    float m_elapsed = 0.0F;
};
