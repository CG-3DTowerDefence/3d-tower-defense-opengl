#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <xaudio2.h>

#include "BattleAudio.h"
#include "Game.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <iostream>
#include <vector>

namespace {
enum Sound : size_t { Bow, Sword, Shield, Heal, Rock, Bolt, Wind, Land, Stage1 };
constexpr std::array names = {"bow.wav", "sword.wav", "shield.wav", "heal.wav", "rock.wav",
    "bolt.wav", "wind.wav", "land.wav", "stage1.wav", "stage2.wav", "stage3.wav", "stage4.wav", "stage5.wav"};
constexpr std::array stages = {"custom_stage", "custom_stage_2", "custom_stage_3", "custom_stage_4", "custom_stage_5"};
constexpr std::array<Sound, static_cast<size_t>(td::TowerClass::Count)> attacks = {
    Bow, Bolt, Sword, Shield, Land, Heal, Heal, Wind
};

struct Clip {
    std::vector<BYTE> samples;
    IXAudio2SourceVoice* voice = nullptr;
    float cooldown = 0;

    // Packaged files use canonical 24 kHz PCM16 with a 44-byte WAV header.
    bool Load(IXAudio2& engine, const std::filesystem::path& path, bool stereo) {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        const auto size = static_cast<std::streamoff>(file.tellg());
        if (size <= 44 || size > 8 * 1024 * 1024) return false;
        file.seekg(0);
        const WORD channels = stereo ? 2 : 1;
        const WORD stride = static_cast<WORD>(channels * 2);
        const WAVEFORMATEX format{WAVE_FORMAT_PCM, channels, 24000, 24000u * stride, stride, 16, 0};
        char header[44];
        const auto bytes = static_cast<UINT32>(size - 44);
        if (!file.read(header, 44) || std::memcmp(header, "RIFF", 4) ||
            std::memcmp(header + 8, "WAVEfmt \x10\0\0\0", 12) ||
            std::memcmp(header + 20, &format, 16) || std::memcmp(header + 36, "data", 4) ||
            std::memcmp(header + 40, &bytes, 4) || bytes % stride) return false;
        samples.resize(bytes);
        return file.read(reinterpret_cast<char*>(samples.data()), bytes) &&
               SUCCEEDED(engine.CreateSourceVoice(&voice, &format));
    }

    void Clear() {
        if (voice) {
            voice->Stop();
            voice->FlushSourceBuffers();
        }
        cooldown = 0;
    }

    void Play(float gain, float pitch, bool loop = false) {
        if (!voice || cooldown > 0) return;
        Clear();
        XAUDIO2_BUFFER buffer{};
        buffer.AudioBytes = static_cast<UINT32>(samples.size());
        buffer.pAudioData = samples.data();
        buffer.LoopCount = loop ? XAUDIO2_LOOP_INFINITE : 0;
        buffer.Flags = XAUDIO2_END_OF_STREAM;
        voice->SetVolume(gain);
        voice->SetFrequencyRatio(pitch);
        if (SUCCEEDED(voice->SubmitSourceBuffer(&buffer))) voice->Start();
        cooldown = 0.095F;
    }
};

struct Action {
    td::EntityId id = td::kInvalidEntity;
    bool fired = false;
    bool second = false;
    bool morph = false;
};
}

struct BattleAudio::Mixer {
    // PartyMode opens MP3s on this same thread. MCI's MPEGVideo driver fails
    // to load in a multithreaded apartment (MCIERR_CANNOT_LOAD_DRIVER).
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IXAudio2* engine = nullptr;
    IXAudio2MasteringVoice* master = nullptr;
    std::array<Clip, names.size()> clips{};
    std::array<Action, CombatCapacityPlan::gridLimit> actions{};
    std::array<float, Game::kCombatVisualEventCapacity> heard{};
    size_t track = Stage1;
    size_t towers = 0;
    int hp = 0;
    int wave = 0;
    bool paused = false;
    bool music = true;
    int musicPercent = 60;
    int effectsPercent = 100;
    int masterPercent = 100;
    bool effects = true;
    bool ended = false;
    float volume = 0;

    ~Mixer() {
        for (auto& clip : clips) if (clip.voice) clip.voice->DestroyVoice();
        if (master) master->DestroyVoice();
        if (engine) engine->Release();
        if (SUCCEEDED(com)) CoUninitialize();
    }

    void Cue(Sound sound, float gain, float pitch = 1.0F) {
        if (effects && effectsPercent > 0)
            clips[sound].Play(gain * static_cast<float>(effectsPercent) / 100.0F, pitch);
    }

    void Observe(const Game& game) {
        for (const auto& tower : game.Towers()) {
            if (!tower.m1Combat) continue;
            const auto cell = tower.placement.cell;
            const auto& state = tower.combat;
            auto& prev = actions[static_cast<size_t>(cell.z * game.Grid().CellsX() + cell.x)];
            const bool morph = state.state == td::TowerState::Morphing;
            if (prev.id != state.id) {
                prev = {};
                Cue(Land, 0.34F);
            }
            if (morph && !prev.morph) Cue(Wind, 0.24F);
            const auto sound = attacks[static_cast<size_t>(tower.cls)];
            if (state.eventFired && !prev.fired) {
                const bool skill = state.state == td::TowerState::SkillStart;
                const float pitch = tower.cls == td::TowerClass::Supporter ? 0.74F : 1.0F;
                Cue(sound, skill ? 0.38F : 0.26F, pitch * (skill ? 0.86F : 1.0F));
                if (skill) Cue(Wind, 0.18F, 0.8F);
            }
            if (state.secondEventFired && !prev.second) Cue(sound, 0.30F, 1.2F);
            prev = {state.id, state.eventFired, state.secondEventFired, morph};
        }
        if (game.Towers().size() < towers) Cue(Wind, 0.23F, 1.3F);
        towers = game.Towers().size();
        if (game.WaveNumber() > wave) Cue(Shield, 0.32F, 0.65F);
        wave = game.WaveNumber();
        if (game.BaseHealth() < hp) Cue(Rock, 0.40F, 0.6F);
        hp = game.BaseHealth();
        if (!ended && !game.IsPlaying()) {
            ended = true;
            if (game.GetPhase() == Game::Phase::Victory) Cue(Heal, 0.42F, 1.18F);
            else Cue(Shield, 0.34F, 0.52F);
        }

        // Delayed impacts may already occupy a slot before their presentation time.
        const auto& events = game.GetCombatVisualEvents();
        for (size_t i = 0; i < events.size(); ++i) {
            const auto& e = events[i];
            if (e.durationSec <= 0 || e.spawnSimTime > game.SimTime() || heard[i] == e.spawnSimTime) continue;
            heard[i] = e.spawnSimTime;
            using Kind = td::CombatVfxKind;
            switch (e.kind) {
            case Kind::EnemyDeath: Cue(e.slotIndex == 1 ? Shield : Land, 0.14F, 1.4F); break;
            case Kind::EnemyRangedShot: Cue(Bow, 0.18F, 0.72F); break;
            case Kind::EnemyOpeningStrike:
            case Kind::EnemyExecuteStrike: Cue(Sword, 0.30F, 0.72F); break;
            case Kind::EnemyMeleeSplash:
            case Kind::SteedImpact:
            case Kind::SpecialistWallSlam: Cue(Land, 0.32F, 0.7F); break;
            case Kind::EnemyRefractionShatter:
            case Kind::EnemyDeflectTrigger: Cue(Shield, 0.26F, 1.4F); break;
            case Kind::EnemyOverloadBurst:
            case Kind::EnemySplitBurst: Cue(Bolt, 0.25F, 0.65F); break;
            case Kind::ObstacleHit: Cue(Rock, 0.18F, 1.6F); break;
            case Kind::EnemyExplodeBurst:
            case Kind::ObstacleBreak: Cue(Rock, 0.38F); break;
            default: break;
            }
        }
    }
};

BattleAudio::BattleAudio(const std::filesystem::path& directory) : mixer(std::make_unique<Mixer>()) {
    auto& m = *mixer;
    if (FAILED(XAudio2Create(&m.engine)) || FAILED(m.engine->CreateMasteringVoice(&m.master))) {
        std::cerr << "[Audio] No playback device. Battle audio disabled.\n";
        return;
    }
    for (size_t i = 0; i < names.size(); ++i) {
        if (!m.clips[i].Load(*m.engine, directory / names[i], i >= Stage1))
            std::cerr << "[Audio] Cannot load " << names[i] << '\n';
    }
}

BattleAudio::~BattleAudio() = default;

void BattleAudio::Reset(const Game& game) {
    auto& m = *mixer;
    for (auto& clip : m.clips) clip.Clear();
    m.actions.fill({});
    m.heard.fill(-1.0F);
    m.hp = game.BaseHealth();
    m.wave = 0;
    m.towers = 0;
    m.ended = false;
    m.volume = 0;
    m.track = Stage1;
    for (size_t i = 0; i < stages.size(); ++i)
        if (game.Level().customId == stages[i]) m.track = Stage1 + i;
    m.clips[m.track].Play(0, 1, true);
}

void BattleAudio::Pause(bool paused) {
    auto& m = *mixer;
    if (!m.master || m.paused == paused) return;
    if (paused) m.engine->StopEngine();
    else m.engine->StartEngine();
    m.paused = paused;
}

void BattleAudio::Update(const Game& game, float delta, bool partyPlaying, bool battle) {
    auto& m = *mixer;
    if (!m.master || m.paused) return;
    // Keep the original battle/menu mix at the default 60 percent.
    const float target = (battle ? 0.70F : 0.45F) * static_cast<float>(m.musicPercent) / 100.0F;
    m.volume = !m.music || partyPlaying ? 0 : std::min(target, m.volume + delta);
    if (auto* voice = m.clips[m.track].voice) voice->SetVolume(m.volume);
    for (size_t i = 0; i < Stage1; ++i)
        m.clips[i].cooldown = std::max(0.0F, m.clips[i].cooldown - delta);
    if (battle) m.Observe(game);
}

bool BattleAudio::MusicEnabled() const { return mixer->music; }
int BattleAudio::MusicVolume() const { return mixer->musicPercent; }
int BattleAudio::EffectsVolume() const { return mixer->effectsPercent; }
int BattleAudio::MasterVolume() const { return mixer->masterPercent; }
void BattleAudio::SetMasterVolume(int percent) {
    mixer->masterPercent = std::clamp(percent, 0, 100);
    if (mixer->master) mixer->master->SetVolume(static_cast<float>(mixer->masterPercent) / 100.0F);
}
void BattleAudio::SetEffectsVolume(int percent) {
    mixer->effectsPercent = std::clamp(percent, 0, 100);
    if (!mixer->effectsPercent)
        for (size_t i = 0; i < Stage1; ++i) mixer->clips[i].Clear();
}
void BattleAudio::SetMusicVolume(int percent) {
    mixer->musicPercent = std::clamp(percent, 0, 100);
}
bool BattleAudio::EffectsEnabled() const { return mixer->effects; }

void BattleAudio::ToggleMusic() {
    mixer->music = !mixer->music;
    std::cout << "[Audio] Stage music " << (mixer->music ? "on" : "off") << '\n';
}

void BattleAudio::ToggleEffects() {
    mixer->effects = !mixer->effects;
    if (!mixer->effects)
        for (size_t i = 0; i < Stage1; ++i) mixer->clips[i].Clear();
    std::cout << "[Audio] Effects " << (mixer->effects ? "on" : "off") << '\n';
}
