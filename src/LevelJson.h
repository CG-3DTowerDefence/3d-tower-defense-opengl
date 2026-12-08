#pragma once

#include "LevelMap.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

std::filesystem::path LevelJsonPath(const std::filesystem::path& directory, LevelId level);
std::optional<std::string> ReadLevelJson(const std::filesystem::path& file);
LevelData ParseLevelJson(std::string_view text, LevelId expected);


// Entries are keyed by the filename stem so custom levels remain independently selectable.
struct LevelFile {
    std::string key;
    std::string label;
    LevelId id;
    std::filesystem::path path;
};

std::string SerializeLevelJson(const LevelData& level);
std::vector<LevelFile> DiscoverLevelFiles(const std::filesystem::path& directory);
std::string CustomLevelKey(std::string_view name);
std::string SaveCustomLevel(const std::filesystem::path& directory, const LevelData& level, std::string_view filename);
