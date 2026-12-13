#include "GpuTimer.h"

GpuTimer::GpuTimer() {
    for (auto& frame : m_frames) {
        glCreateQueries(GL_TIMESTAMP, StampCount, frame.queries.data());
    }
}

GpuTimer::~GpuTimer() {
    for (const auto& frame : m_frames) {
        glDeleteQueries(StampCount, frame.queries.data());
    }
}

void GpuTimer::Poll(const std::function<void(const Sample&)>& consume, std::uint64_t completedThrough) {
    while (m_pending > 0) {
        const auto& frame = m_frames[m_read];
        // An external fence can certify completion before the driver publishes
        // availability. Only the benchmark supplies that certified sequence.
        if (frame.sequence > completedThrough) {
            GLuint ready = GL_FALSE;
            glGetQueryObjectuiv(frame.queries[OverlayEnd], GL_QUERY_RESULT_AVAILABLE, &ready);
            if (ready != GL_TRUE) break;
        }
        std::array<GLuint64, StampCount> timestamps{};
        for (std::size_t i = 0; i < timestamps.size(); ++i) {
            glGetQueryObjectui64v(frame.queries[i], GL_QUERY_RESULT, &timestamps[i]);
        }
        const auto milliseconds = [&timestamps](Stamp first, Stamp last) {
            return static_cast<double>(timestamps[last] - timestamps[first]) * 1.0e-6;
        };
        m_latest = Sample{milliseconds(Start, AtmosphereEnd),
                          frame.clouds ? milliseconds(CloudShadowStart, CloudShadowEnd) +
                                         milliseconds(SkyboxEnd, CloudTraceEnd) : 0.0,
                          frame.clouds ? milliseconds(CloudShadowStart, CloudShadowEnd) : 0.0,
                          milliseconds(AtmosphereEnd, GpuCullEnd) + milliseconds(RetestHiZEnd, RetestCullEnd),
                          milliseconds(GpuCullEnd, ShadowEnd),
                          frame.spotSlots > 0 ? milliseconds(ShadowEnd, SpotShadowEnd) : 0.0,
                          frame.vxgi ? milliseconds(CloudShadowEnd, VxgiInjectEnd) : 0.0,
                          milliseconds(PortalEnd, RetestHiZStart) + milliseconds(RetestCullEnd, OpaqueEnd),
                          milliseconds(RetestHiZStart, RetestHiZEnd) + milliseconds(OpaqueEnd, HiZBuildEnd),
                          milliseconds(HiZBuildEnd, DecalEnd),
                          milliseconds(DecalEnd, TileCullEnd), milliseconds(TileCullEnd, SsaoEnd),
                          milliseconds(SsaoEnd, DeferredEnd),
                          milliseconds(DeferredEnd, SsssEnd),
                          milliseconds(SsssEnd, SkyboxEnd),
                          frame.vxgi ? milliseconds(CloudTraceEnd, VxgiTraceEnd) : 0.0,
                          milliseconds(VxgiTraceEnd, SsrEnd),
                          frame.ssgi ? milliseconds(SsrEnd, SsgiEnd) : 0.0,
                          frame.fluid ? milliseconds(VxgiInjectEnd, FluidEnd) : 0.0,
                          frame.water ? milliseconds(WaterStart, WaterEnd) : 0.0,
                          milliseconds(SsgiEnd, WaterStart) + milliseconds(VfxComputeEnd, WboitStart) +
                              milliseconds(WboitEnd, TransparentEnd),
                          milliseconds(TransparentEnd, ParticleComputeEnd),
                          milliseconds(ParticleComputeEnd, ParticleDrawEnd),
                          milliseconds(ParticleDrawEnd, VolumetricEnd),
                          milliseconds(VolumetricEnd, DofEnd),
                          milliseconds(DofEnd, TaaEnd),
                          milliseconds(TaaEnd, MotionBlurEnd),
                          milliseconds(MotionBlurEnd, AutoExposureEnd),
                          milliseconds(AutoExposureEnd, BloomEnd),
                          milliseconds(BloomEnd, PresentEnd),
                          milliseconds(PreFxaaEnd, FxaaEnd),
                          milliseconds(PresentEnd, PreFxaaEnd) + milliseconds(FxaaEnd, OverlayEnd),
                          milliseconds(Start, OverlayEnd), frame.offscreen, frame.shadowLayers,
                          frame.path, frame.deferredMode, frame.lightCount, frame.ltcLights,
                          milliseconds(WaterEnd, VfxComputeEnd), milliseconds(WboitStart, WboitEnd),
                          milliseconds(FluidEnd, PortalEnd),
                          frame.sequence};
        if (consume) consume(*m_latest);
        m_read = (m_read + 1) % m_frames.size();
        --m_pending;
    }
}

void GpuTimer::Begin(bool offscreen, int shadowLayers, RenderPath path, DeferredMode deferredMode, int lightCount,
                     int spotSlots, bool ssgi, bool vxgi, bool clouds, int ltcLights) {
    ++m_sequence;
    m_recording = m_pending < m_frames.size();
    if (m_recording) {
        m_frames[m_write].sequence = m_sequence;
        m_frames[m_write].offscreen = offscreen;
        m_frames[m_write].shadowLayers = shadowLayers;
        m_frames[m_write].path = path;
        m_frames[m_write].deferredMode = deferredMode;
        m_frames[m_write].lightCount = lightCount;
        m_frames[m_write].spotSlots = spotSlots;
        m_frames[m_write].ssgi = ssgi;
        m_frames[m_write].vxgi = vxgi;
        m_frames[m_write].clouds = clouds;
        m_frames[m_write].ltcLights = ltcLights;
        Mark(Start);
    }
}

void GpuTimer::Mark(Stamp stamp, bool active) {
    if (m_recording) {
        if (stamp == FluidEnd) m_frames[m_write].fluid = active;
        if (stamp == WaterEnd) m_frames[m_write].water = active;
        glQueryCounter(m_frames[m_write].queries[stamp], GL_TIMESTAMP);
    }
}

void GpuTimer::End() {
    if (m_recording) {
        Mark(OverlayEnd);
        m_write = (m_write + 1) % m_frames.size();
        ++m_pending;
        m_recording = false;
    }
}
