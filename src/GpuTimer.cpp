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

void GpuTimer::Poll() {
    while (m_pending > 0) {
        const auto& frame = m_frames[m_read];
        GLuint ready = GL_FALSE;
        glGetQueryObjectuiv(frame.queries[OverlayEnd], GL_QUERY_RESULT_AVAILABLE, &ready);
        if (ready != GL_TRUE) {
            break;
        }
        std::array<GLuint64, StampCount> timestamps{};
        for (std::size_t i = 0; i < timestamps.size(); ++i) {
            glGetQueryObjectui64v(frame.queries[i], GL_QUERY_RESULT, &timestamps[i]);
        }
        const auto milliseconds = [&timestamps](Stamp first, Stamp last) {
            return static_cast<double>(timestamps[last] - timestamps[first]) * 1.0e-6;
        };
        m_latest = Sample{milliseconds(Start, ShadowEnd), milliseconds(ShadowEnd, OpaqueEnd),
                          milliseconds(OpaqueEnd, TileCullEnd), milliseconds(TileCullEnd, SsaoEnd),
                          milliseconds(SsaoEnd, DeferredEnd),
                          milliseconds(DeferredEnd, SkyboxEnd),
                          milliseconds(SkyboxEnd, TransparentEnd), milliseconds(TransparentEnd, BloomEnd),
                          milliseconds(BloomEnd, PresentEnd), milliseconds(PresentEnd, OverlayEnd),
                          milliseconds(Start, OverlayEnd), frame.offscreen, frame.shadowLayers,
                          frame.path, frame.deferredMode, frame.lightCount};
        m_read = (m_read + 1) % m_frames.size();
        --m_pending;
    }
}

void GpuTimer::Begin(bool offscreen, int shadowLayers, RenderPath path, DeferredMode deferredMode, int lightCount) {
    m_recording = m_pending < m_frames.size();
    if (m_recording) {
        m_frames[m_write].offscreen = offscreen;
        m_frames[m_write].shadowLayers = shadowLayers;
        m_frames[m_write].path = path;
        m_frames[m_write].deferredMode = deferredMode;
        m_frames[m_write].lightCount = lightCount;
        Mark(Start);
    }
}

void GpuTimer::Mark(Stamp stamp) {
    if (m_recording) {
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
