#pragma once

#include <filesystem>
#include <string_view>

struct GLFWwindow;

// Opt-in, real-OpenGL capture of the four presentation-death styles.
void RunDeathGhostVisual(GLFWwindow* window, const std::filesystem::path& shaders,
                         const std::filesystem::path& hdr, std::string_view style,
                         const std::filesystem::path& outputDirectory);
