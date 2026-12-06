#pragma once

#include "MaterialData.h"

#include <filesystem>
#include <vector>

template<class T>
struct DecodedImage {
    int width = 0;
    int height = 0;
    std::vector<T> rgba;
    explicit operator bool() const { return !rgba.empty(); }
};

DecodedImage<unsigned char> DecodeMaterialImage(const MaterialImage& image, const std::filesystem::path& directory);
DecodedImage<float> DecodeHdrImage(const std::filesystem::path& path);
