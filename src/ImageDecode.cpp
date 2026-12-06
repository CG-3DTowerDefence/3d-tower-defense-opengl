#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_HDR
#define STBI_NO_STDIO
#include <stb_image.h>

#include "ImageDecode.h"

#include <fstream>
#include <limits>
#include <memory>
#include <string_view>

namespace {

std::vector<unsigned char> ReadImageFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        return {};
    }
    const auto size = file.tellg();
    if (size <= 0 || size > std::numeric_limits<int>::max()) {
        return {};
    }
    std::vector<unsigned char> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) {
        return {};
    }
    return bytes;
}

std::vector<unsigned char> DecodeDataUri(std::string_view uri) {
    const auto comma = uri.find(',');
    if (comma == std::string_view::npos || uri.substr(0, comma).find(";base64") == std::string_view::npos) {
        return {};
    }
    constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::vector<unsigned char> bytes;
    unsigned int group = 0;
    int bits = 0;
    for (const char ch : uri.substr(comma + 1)) {
        if (ch == '=') {
            break;
        }
        const auto sextet = alphabet.find(ch);
        if (sextet == std::string_view::npos) {
            return {};
        }
        group = (group << 6U) | static_cast<unsigned int>(sextet);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            bytes.push_back(static_cast<unsigned char>((group >> bits) & 0xffU));
        }
    }
    return bytes;
}

template<class T, class Loader>
DecodedImage<T> Decode(const std::vector<unsigned char>& bytes, Loader load) {
    if (bytes.empty() || bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        return {};
    }
    DecodedImage<T> result;
    std::unique_ptr<T, decltype(&stbi_image_free)> pixels(
        load(bytes.data(), static_cast<int>(bytes.size()), &result.width, &result.height, nullptr, 4),
        stbi_image_free);
    if (pixels) {
        const auto count = static_cast<std::size_t>(result.width) * result.height * 4;
        result.rgba.assign(pixels.get(), pixels.get() + count);
    }
    return result;
}

} // namespace

DecodedImage<unsigned char> DecodeMaterialImage(const MaterialImage& image, const std::filesystem::path& directory) {
    if (!image.embedded.empty()) {
        return Decode<unsigned char>(image.embedded, stbi_load_from_memory);
    }
    if (image.uri.rfind("data:", 0) == 0) {
        return Decode<unsigned char>(DecodeDataUri(image.uri), stbi_load_from_memory);
    }
    if (image.uri.empty() || image.uri.find("://") != std::string::npos) {
        return {};
    }
    return Decode<unsigned char>(ReadImageFile(directory / std::filesystem::u8path(image.uri)),
                                 stbi_load_from_memory);
}

DecodedImage<float> DecodeHdrImage(const std::filesystem::path& path) {
    const auto bytes = ReadImageFile(path);
    if (bytes.empty() || !stbi_is_hdr_from_memory(bytes.data(), static_cast<int>(bytes.size()))) {
        return {};
    }
    return Decode<float>(bytes, stbi_loadf_from_memory);
}
