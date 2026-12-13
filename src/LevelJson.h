#pragma once

#include "LevelMap.h"

#include <filesystem>
#include <stdexcept>
#include <optional>
#include <string>
#include <string_view>

struct LevelSizeError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

std::filesystem::path LevelJsonPath(const std::filesystem::path& directory, LevelId level);
std::filesystem::path CustomLevelsDirectory(const std::filesystem::path& directory);
std::filesystem::path AutosavePath(const std::filesystem::path& directory);
std::optional<std::string> ReadLevelJson(const std::filesystem::path& file);
LevelData ParseLevelJson(std::string_view text, LevelId expected, bool requireConnected = true);


// Entries are keyed by the filename stem so custom levels remain independently selectable.
struct LevelFile {
    std::string key;
    std::string label;
    std::string displayName;
    LevelId id = LevelId::Custom;
    std::filesystem::path path;
    int cols = 16;
    int rows = 8;
    int enemyCount = 30;
    bool readOnly = false;
    std::size_t builtinNumber = 0;
};

std::string SerializeLevelJson(const LevelData& level);
std::vector<LevelFile> DiscoverLevelFiles(const std::filesystem::path& directory);
std::optional<std::size_t> NextBuiltinLevel(const std::vector<LevelFile>& levels, std::string_view currentKey);
std::string CustomLevelKey(std::string_view name);
std::string SaveCustomLevel(const std::filesystem::path& directory, const LevelData& level, std::string_view filename);
bool DeleteCustomLevel(const std::filesystem::path& directory, const std::filesystem::path& filePath);
std::string RenameCustomLevel(const std::filesystem::path& directory, const std::filesystem::path& oldPath,
                              const LevelData& level, std::string_view newFilename);
bool HasAutosaveDraft(const std::filesystem::path& directory);
void SaveAutosaveDraft(const std::filesystem::path& directory, const LevelData& level);
std::optional<LevelData> LoadAutosaveDraft(const std::filesystem::path& directory);
void ClearAutosaveDraft(const std::filesystem::path& directory);
