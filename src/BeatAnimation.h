#pragma once

#include <glm/glm.hpp>

#include <cmath>

struct BeatFrame {
    double songSeconds = 0.0;
    double bpm = 124.0;
    double offsetSeconds = 0.0;
    float strength = 0.0F;
    bool enabled = false;
    bool hasAudio = false;

    const char* Status() const {
        if (!enabled) {
            return nullptr;
        }
        return hasAudio ? "Party Mode: ON" : "Party Mode: ON (silent preview)";
    }
};

inline glm::mat4 BeatDeformation(const BeatFrame& frame, float phaseOffset) {
    if (frame.strength == 0.0F) {
        return glm::mat4{1.0F};
    }

    constexpr double turn = 6.283185307179586;
    const double beats = (frame.songSeconds - frame.offsetSeconds) * frame.bpm / 60.0 + phaseOffset;
    const double angle = turn * std::fmod(beats, 1.0);
    const float pulse = static_cast<float>(std::cos(angle));
    const float amplitude = pulse >= 0.0F ? 0.22F : 0.14F;
    const float height = 1.0F - frame.strength * amplitude * pulse;
    const float width = 1.0F / std::sqrt(height);
    const float lean = frame.strength * 0.085F * static_cast<float>(std::sin(angle));

    // Only positive local height contributes to the lean. Every bottom vertex stays at y = 0.
    glm::mat4 pose{1.0F};
    pose[0][0] = width;
    pose[1][0] = lean;
    pose[1][1] = height;
    pose[2][2] = width;
    return pose;
}
