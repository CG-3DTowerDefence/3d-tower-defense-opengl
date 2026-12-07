#pragma once

#include "RenderPath.h"

#include <glad/glad.h>

#include <array>
#include <cstddef>
#include <optional>

class GpuTimer {
public:
    enum Stamp { Start, AtmosphereEnd, GpuCullEnd, ShadowEnd, SpotShadowEnd, CloudShadowStart, CloudShadowEnd,
                 VxgiInjectEnd, RetestHiZStart, RetestHiZEnd,
                 RetestCullEnd, OpaqueEnd, HiZBuildEnd, DecalEnd, TileCullEnd, SsaoEnd, DeferredEnd, SkyboxEnd,
                 CloudTraceEnd, VxgiTraceEnd, SsrEnd, SsgiEnd, FluidSimEnd, WaterEnd, TransparentEnd, ParticleComputeEnd, ParticleDrawEnd,
                 VolumetricEnd, DofEnd, TaaEnd, MotionBlurEnd, AutoExposureEnd, BloomEnd,
                 PresentEnd, PreFxaaEnd, FxaaEnd, OverlayEnd, StampCount };

    struct Sample {
        double atmosphere;
        double clouds;
        double cloudShadow;
        double gpuCull;
        double shadow;
        double spotShadow;
        double vxgiInject;
        double opaque;
        double hizBuild;
        double decal;
        double tileCull;
        double ssao;
        double deferredLight;
        double skybox;
        double vxgiTrace;
        double ssr;
        double ssgi;
        double fluidSim;
        double water;
        double transparent;
        double particleCompute;
        double particleDraw;
        double volumetric;
        double dof;
        double taa;
        double motionBlur;
        double autoExposure;
        double bloom;
        double present;
        double fxaa;
        double overlay;
        double total;
        bool offscreen;
        int shadowLayers;
        RenderPath path;
        DeferredMode deferredMode;
        int lightCount;
        int ltcLights;
    };

    GpuTimer();
    ~GpuTimer();
    GpuTimer(const GpuTimer&) = delete;
    GpuTimer& operator=(const GpuTimer&) = delete;

    void Poll();
    void Begin(bool offscreen, int shadowLayers, RenderPath path, DeferredMode deferredMode, int lightCount,
               int spotSlots, bool ssgi, bool vxgi, bool clouds, int ltcLights);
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
        int ltcLights = 0;
        int spotSlots = 0;
        bool ssgi = false;
        bool vxgi = false;
        bool clouds = false;
    };
    std::array<Frame, 4> m_frames;
    std::size_t m_read = 0;
    std::size_t m_write = 0;
    std::size_t m_pending = 0;
    bool m_recording = false;
    std::optional<Sample> m_latest;
};
