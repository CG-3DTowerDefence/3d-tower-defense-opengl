#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>

#include "PartyMode.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <optional>
#include <utility>

namespace {

constexpr double kFadeSeconds = 0.15;
constexpr double kPollSeconds = 0.05;

bool Send(MCIDEVICEID device, UINT message, DWORD_PTR flags, DWORD_PTR data, const char* action) {
    const auto error = mciSendCommandW(device, message, flags, data);
    if (error != 0) {
        std::cerr << "[Party] " << action << " failed (Windows MCI " << error << ").\n";
    }
    return error == 0;
}

std::optional<DWORD_PTR> ReadStatus(MCIDEVICEID device, DWORD item) {
    MCI_STATUS_PARMS status{};
    status.dwItem = item;
    if (Send(device, MCI_STATUS, MCI_STATUS_ITEM | MCI_WAIT,
             reinterpret_cast<DWORD_PTR>(&status), "Reading the audio clock")) {
        return status.dwReturn;
    }
    return std::nullopt;
}

} // namespace

PartyMode::PartyMode(std::filesystem::path projectAudio) : m_projectAudio(std::move(projectAudio)) {}

PartyMode::~PartyMode() {
    CloseTrack();
}

void PartyMode::Toggle(bool paused) {
    if (m_frame.enabled) {
        m_frame.enabled = false;
        CloseTrack();
        return;
    }

    m_frame = {};
    m_frame.enabled = true;
    m_initialOffset = 0.0;
    m_offsetChanges.clear();
    std::error_code error;
    const auto current = std::filesystem::current_path(error);
    const auto localAudio = error ? m_projectAudio : current / "assets" / "audio";
    const std::array directories{localAudio.lexically_normal(), m_projectAudio.lexically_normal()};
    const auto startTrack = [&](const std::filesystem::path& directory, const char* name) {
        const auto track = directory / name;
        if (!std::filesystem::is_regular_file(track, error) || !OpenTrack(track)) {
            return false;
        }
        if (!paused && !PlayFromStart()) {
            CloseTrack();
            return false;
        }
        m_frame.hasAudio = true;
        m_audioStarted = !paused;
        ReadTiming(directory);
        std::cout << "[Party] Loaded " << name << ".\n" << std::flush;
        return true;
    };
    for (std::size_t i = 0; i < directories.size(); ++i) {
        const auto& directory = directories[i];
        if (i != 0 && directory == directories.front()) {
            continue;
        }
        for (const auto* name : {"pengyoudejiu.mp3", "pengyoudejiu.wav"}) {
            if (startTrack(directory, name)) {
                return;
            }
        }
    }
    if (startTrack(m_projectAudio, "party-dj.mp3")) {
        return;
    }
    const auto localSettings = localAudio / "party-beat.txt";
    ReadTiming(std::filesystem::is_regular_file(localSettings, error) ? localAudio : m_projectAudio);
    std::cerr << "[Party] No playable party track in assets/audio. Using the silent beat preview.\n";
}

void PartyMode::ReadTiming(const std::filesystem::path& directory) {
    std::ifstream settings(directory / "party-beat.txt");
    if (!settings) {
        return;
    }
    double bpm = 0.0, offset = 0.0;
    if (!(settings >> bpm >> offset) || !(bpm >= 30.0 && bpm <= 300.0) || !(std::abs(offset) <= 60.0)) {
        std::cerr << "[Party] Invalid party-beat.txt. Expected BPM (30-300) and offset seconds (-60 to 60).\n";
        return;
    }
    m_frame.bpm = bpm;
    m_frame.offsetSeconds = m_initialOffset = offset;

    double previousSeconds = 0.0;
    while (settings >> std::ws && !settings.eof()) {
        OffsetChange change{};
        if (!(settings >> change.trackSeconds >> change.offsetSeconds) ||
            !std::isfinite(change.trackSeconds) || change.trackSeconds <= previousSeconds ||
            !(std::abs(change.offsetSeconds) <= 60.0)) {
            std::cerr << "[Party] Invalid offset change. Expected increasing track seconds and an offset.\n";
            m_offsetChanges.clear();
            break;
        }
        previousSeconds = change.trackSeconds;
        m_offsetChanges.push_back(change);
    }
}

void PartyMode::UpdateBeatOffset() {
    constexpr double transitionSeconds = 0.35;
    double offset = m_initialOffset;
    for (const auto& change : m_offsetChanges) {
        if (m_frame.songSeconds < change.trackSeconds) {
            break;
        }
        const double t = std::min((m_frame.songSeconds - change.trackSeconds) / transitionSeconds, 1.0);
        const double blend = t * t * (3.0 - 2.0 * t);
        offset += (change.offsetSeconds - offset) * blend;
    }
    m_frame.offsetSeconds = offset;
}

bool PartyMode::OpenTrack(const std::filesystem::path& file) {
    MCI_OPEN_PARMSW open{};
    open.lpstrElementName = file.c_str();
    open.lpstrDeviceType = file.extension() == L".wav" ? L"waveaudio" : L"MPEGVideo";
    if (!Send(0, MCI_OPEN, MCI_OPEN_ELEMENT | MCI_OPEN_TYPE | MCI_WAIT,
              reinterpret_cast<DWORD_PTR>(&open), "Opening the local party track")) {
        return false;
    }
    m_device = open.wDeviceID;
    MCI_SET_PARMS format{};
    format.dwTimeFormat = MCI_FORMAT_MILLISECONDS;
    if (!Send(m_device, MCI_SET, MCI_SET_TIME_FORMAT | MCI_WAIT,
              reinterpret_cast<DWORD_PTR>(&format), "Setting the audio time format")) {
        CloseTrack();
        return false;
    }
    return true;
}

bool PartyMode::PlayFromStart() const {
    MCI_PLAY_PARMS play{};
    return Send(m_device, MCI_PLAY, MCI_FROM, reinterpret_cast<DWORD_PTR>(&play), "Playing the party track");
}

void PartyMode::SyncAudio(double deltaSeconds) {
    m_pollRemaining -= deltaSeconds;
    if (m_pollRemaining > 0.0) {
        return;
    }
    m_pollRemaining = kPollSeconds;
    const auto mode = ReadStatus(m_device, MCI_STATUS_MODE);
    if (!mode) {
        CloseTrack();
    } else if (*mode == MCI_MODE_STOP) {
        if (PlayFromStart()) {
            m_frame.songSeconds = 0.0;
            std::cout << "[Party] Looping the track.\n" << std::flush;
        } else {
            CloseTrack();
        }
    } else if (const auto position = ReadStatus(m_device, MCI_STATUS_POSITION)) {
        const double correction = static_cast<double>(*position) * 0.001 - m_frame.songSeconds;
        // The driver clock corrects long-term drift while wall time smooths coarse audio samples.
        const double adjustment = std::abs(correction) < 0.10 ? correction * 0.35 : correction;
        m_frame.songSeconds = std::max(0.0, m_frame.songSeconds + adjustment);
    } else {
        CloseTrack();
    }
}

void PartyMode::Update(double deltaSeconds, bool paused) {
    const float blendStep = static_cast<float>(deltaSeconds / kFadeSeconds);
    if (!m_frame.enabled) {
        m_frame.strength = std::max(0.0F, m_frame.strength - blendStep);
        return;
    }
    if (paused) {
        if (m_device && m_audioStarted && !m_audioPaused) {
            MCI_GENERIC_PARMS command{};
            m_audioPaused = Send(m_device, MCI_PAUSE, MCI_WAIT,
                                 reinterpret_cast<DWORD_PTR>(&command), "Pausing the party track");
            if (!m_audioPaused) {
                CloseTrack();
            }
        }
        return;
    }
    if (m_device && !m_audioStarted) {
        m_audioStarted = PlayFromStart();
        if (!m_audioStarted) {
            CloseTrack();
        }
    } else if (m_device && m_audioPaused) {
        MCI_GENERIC_PARMS command{};
        if (!Send(m_device, MCI_RESUME, MCI_WAIT, reinterpret_cast<DWORD_PTR>(&command), "Resuming the party track")) {
            CloseTrack();
        }
        m_audioPaused = false;
    }
    m_frame.songSeconds += deltaSeconds;
    m_frame.strength = std::min(1.0F, m_frame.strength + blendStep);
    if (m_device) {
        SyncAudio(deltaSeconds);
    }
    UpdateBeatOffset();
}

void PartyMode::CloseTrack() {
    if (m_device) {
        MCI_GENERIC_PARMS command{};
        const auto data = reinterpret_cast<DWORD_PTR>(&command);
        Send(m_device, MCI_STOP, MCI_WAIT, data, "Stopping the party track");
        Send(m_device, MCI_CLOSE, MCI_WAIT, data, "Closing the party track");
        m_device = 0;
    }
    m_frame.hasAudio = false;
    m_audioStarted = false;
    m_audioPaused = false;
    m_pollRemaining = 0.0;
}

void PartyMode::Reset() {
    CloseTrack();
    m_frame = {};
    m_initialOffset = 0.0;
    m_offsetChanges.clear();
}
