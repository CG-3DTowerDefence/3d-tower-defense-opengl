#pragma once

#include "RenderPath.h"

#include <glad/glad.h>

#include <array>
#include <cstddef>
#include <optional>

class GpuTimer {
public:
    enum Stamp { Start, ShadowEnd, OpaqueEnd, TileCullEnd, SsaoEnd, DeferredEnd, SkyboxEnd,
                 TransparentEnd, BloomEnd, PresentEnd, OverlayEnd, StampCount };

    struct Sample {
        double shadow;
        double opaque;
        double tileCull;
        double ssao;
        double deferredLight;
        double skybox;
        double transparent;
        double bloom;
        double present;
        double overlay;
        double total;
        bool offscreen;
        int shadowLayers;
        RenderPath path;
        DeferredMode deferredMode;
        int lightCount;
    };

    GpuTimer();
    ~GpuTimer();
    GpuTimer(const GpuTimer&) = delete;
    GpuTimer& operator=(const GpuTimer&) = delete;

    void Poll();
    void Begin(bool offscreen, int shadowLayers, RenderPath path, DeferredMode deferredMode, int lightCount);
    void Mark(Stamp stamp);
    void End();
    const std::optional<Sample>& Latest() const { return m_latest; }

private:
    struct Frame {
        std::array<GLuint, StampCount> queries{};
        bool offscreen = false;
        int shadowLayers = 0;
        RenderPath path = RenderPath::Legacy;
        DeferredMode deferredMode = DeferredMode::Fullscreen;
        int lightCount = 0;
    };
    std::array<Frame, 4> m_frames;
    std::size_t m_read = 0;
    std::size_t m_write = 0;
    std::size_t m_pending = 0;
    bool m_recording = false;
    std::optional<Sample> m_latest;
};
