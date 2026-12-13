#pragma once

#include "RenderPath.h"

#include <glad/glad.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>

class GpuTimer {
public:
    enum Stamp { Start, AtmosphereEnd, GpuCullEnd, ShadowEnd, SpotShadowEnd, CloudShadowStart, CloudShadowEnd,
                 VxgiInjectEnd, FluidEnd, PortalEnd, RetestHiZStart, RetestHiZEnd,
                 RetestCullEnd, OpaqueEnd, HiZBuildEnd, DecalEnd, TileCullEnd, SsaoEnd, DeferredEnd, SsssEnd, SkyboxEnd,
                 CloudTraceEnd, VxgiTraceEnd, SsrEnd, SsgiEnd, WaterStart, WaterEnd, VfxComputeEnd,
                 WboitStart, WboitEnd, TransparentEnd, ParticleComputeEnd, ParticleDrawEnd,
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
        double ssss;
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
        double vfxCompute;
        double wboit;
        double portal;
        std::uint64_t sequence;
    };

    GpuTimer();
    ~GpuTimer();
    GpuTimer(const GpuTimer&) = delete;
    GpuTimer& operator=(const GpuTimer&) = delete;

    void Poll(const std::function<void(const Sample&)>& consume = {}, std::uint64_t completedThrough = 0);
    void Begin(bool offscreen, int shadowLayers, RenderPath path, DeferredMode deferredMode, int lightCount,
               int spotSlots, bool ssgi, bool vxgi, bool clouds, int ltcLights);
    void Mark(Stamp stamp, bool active = true);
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
        bool fluid = false;
        bool water = false;
        bool ssgi = false;
        bool vxgi = false;
        bool clouds = false;
        std::uint64_t sequence = 0;
    };
    std::array<Frame, 4> m_frames;
    std::size_t m_read = 0;
    std::size_t m_write = 0;
    std::size_t m_pending = 0;
    bool m_recording = false;
    std::uint64_t m_sequence = 0;
    std::optional<Sample> m_latest;
};
