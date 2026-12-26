#pragma once
#include <filesystem>
#include <memory>

class Game;

class BattleAudio {
public:
    explicit BattleAudio(const std::filesystem::path& directory);
    ~BattleAudio();
    void Reset(const Game& game);
    void Pause(bool paused);
    void Update(const Game& game, float delta, bool partyPlaying, bool battle);
    void ToggleMusic();
    void ToggleEffects();
    bool MusicEnabled() const;
    int MusicVolume() const;
    void SetMusicVolume(int percent);
    bool EffectsEnabled() const;

private:
    struct Mixer;
    std::unique_ptr<Mixer> mixer;
};
