#pragma once

#include "BeatAnimation.h"

#include <cstdint>
#include <filesystem>
#include <vector>

class PartyMode {
public:
    explicit PartyMode(std::filesystem::path projectAudio);
    ~PartyMode();
    PartyMode(const PartyMode&) = delete;
    PartyMode& operator=(const PartyMode&) = delete;

    void Toggle(bool paused);
    void Update(double deltaSeconds, bool paused);
    void Reset();
    const BeatFrame& Frame() const { return m_frame; }

private:
    struct OffsetChange {
        double trackSeconds;
        double offsetSeconds;
    };

    bool OpenTrack(const std::filesystem::path& file);
    bool PlayFromStart() const;
    void ReadTiming(const std::filesystem::path& directory);
    void UpdateBeatOffset();
    void SyncAudio(double deltaSeconds);
    void CloseTrack();

    std::filesystem::path m_projectAudio;
    BeatFrame m_frame;
    std::uint32_t m_device = 0;
    bool m_audioPaused = false;
    bool m_audioStarted = false;
    double m_pollRemaining = 0.0;
    double m_initialOffset = 0.0;
    std::vector<OffsetChange> m_offsetChanges;
};
