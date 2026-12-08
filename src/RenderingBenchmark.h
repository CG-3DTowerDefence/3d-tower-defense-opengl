#pragma once

#include <filesystem>
#include <string_view>

struct GLFWwindow;

// Runs one isolated Step 17 replay and writes raw per-frame timings or a tile histogram.
void RunRenderingBenchmark(GLFWwindow* window, const std::filesystem::path& shaders,
                           const std::filesystem::path& hdr, std::string_view scenario,
                           std::string_view variant, const std::filesystem::path& output, bool histogram);
