#include "BackdropManifest.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <unordered_map>
#include <variant>

namespace {

constexpr std::size_t kMaxManifestBytes = 2U * 1024U * 1024U;
constexpr std::size_t kMaxBackdropAssets = 128U;
constexpr std::size_t kMaxBackdropInstances = 2048U;
constexpr std::size_t kMaxBackdropLights = 128U;

struct JsonValue {
    using Array = std::vector<JsonValue>;
    using Object = std::map<std::string, JsonValue, std::less<>>;
    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> data;
};

class JsonParser {
public:
    explicit JsonParser(std::string_view text) : m_text(text) {
        if (m_text.size() >= 3U && m_text.substr(0, 3) == "\xEF\xBB\xBF") {
            m_offset = 3U;
        }
    }

    JsonValue Parse() {
        auto root = ParseValue(0);
        if (Peek() != '\0' || m_offset != m_text.size()) {
            Fail("trailing content");
        }
        return root;
    }

private:
    [[noreturn]] void Fail(const char* message) const {
        throw std::runtime_error("Backdrop JSON byte " + std::to_string(m_offset + 1U) + ": " + message);
    }

    char Peek() {
        while (m_offset < m_text.size()) {
            const char c = m_text[m_offset];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++m_offset;
                continue;
            }
            return c;
        }
        return '\0';
    }

    bool Take(char ch) {
        if (Peek() != ch || m_offset >= m_text.size()) {
            return false;
        }
        ++m_offset;
        return true;
    }

    void Require(char ch) {
        if (!Take(ch)) {
            Fail("unexpected token");
        }
    }

    bool Literal(std::string_view token) {
        if (m_text.substr(m_offset, token.size()) != token) {
            return false;
        }
        m_offset += token.size();
        return true;
    }

    char Next() {
        if (m_offset >= m_text.size()) {
            Fail("unexpected end of input");
        }
        return m_text[m_offset++];
    }

    unsigned Hex4() {
        unsigned code = 0U;
        for (int i = 0; i < 4; ++i) {
            const char c = Next();
            unsigned digit = 16U;
            if (c >= '0' && c <= '9') {
                digit = static_cast<unsigned>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                digit = 10U + static_cast<unsigned>(c - 'a');
            } else if (c >= 'A' && c <= 'F') {
                digit = 10U + static_cast<unsigned>(c - 'A');
            } else {
                Fail("invalid unicode escape");
            }
            code = code * 16U + digit;
        }
        return code;
    }

    void AppendUtf8(std::string& out, unsigned code) {
        if (code >= 0xD800U && code <= 0xDBFFU) {
            if (Next() != '\\' || Next() != 'u') {
                Fail("missing low surrogate");
            }
            const unsigned low = Hex4();
            if (low < 0xDC00U || low > 0xDFFFU) {
                Fail("invalid low surrogate");
            }
            code = 0x10000U + ((code - 0xD800U) << 10U) + (low - 0xDC00U);
        } else if (code >= 0xDC00U && code <= 0xDFFFU) {
            Fail("unexpected low surrogate");
        }
        if (code < 0x80U) {
            out += static_cast<char>(code);
        } else if (code < 0x800U) {
            out += static_cast<char>(0xC0U | (code >> 6U));
            out += static_cast<char>(0x80U | (code & 0x3FU));
        } else if (code < 0x10000U) {
            out += static_cast<char>(0xE0U | (code >> 12U));
            out += static_cast<char>(0x80U | ((code >> 6U) & 0x3FU));
            out += static_cast<char>(0x80U | (code & 0x3FU));
        } else {
            out += static_cast<char>(0xF0U | (code >> 18U));
            out += static_cast<char>(0x80U | ((code >> 12U) & 0x3FU));
            out += static_cast<char>(0x80U | ((code >> 6U) & 0x3FU));
            out += static_cast<char>(0x80U | (code & 0x3FU));
        }
    }

    std::string ParseString() {
        Require('"');
        std::string out;
        for (char ch = Next(); ch != '"'; ch = Next()) {
            if (static_cast<unsigned char>(ch) < 0x20U) {
                Fail("control character in string");
            }
            if (ch != '\\') {
                out += ch;
                continue;
            }
            const char esc = Next();
            if (esc == 'u') {
                AppendUtf8(out, Hex4());
                continue;
            }
            switch (esc) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                default: Fail("invalid string escape");
            }
        }
        return out;
    }

    void SkipDigits() {
        const std::size_t start = m_offset;
        while (m_offset < m_text.size() && m_text[m_offset] >= '0' && m_text[m_offset] <= '9') {
            ++m_offset;
        }
        if (m_offset == start) {
            Fail("expected number");
        }
    }

    double ParseNumber() {
        const std::size_t start = m_offset;
        if (m_offset < m_text.size() && m_text[m_offset] == '-') {
            ++m_offset;
        }
        if (!Literal("0")) {
            SkipDigits();
        }
        if (Literal(".")) {
            SkipDigits();
        }
        if (Literal("e") || Literal("E")) {
            if (!Literal("+")) {
                Literal("-");
            }
            SkipDigits();
        }
        double value = 0.0;
        const auto res = std::from_chars(m_text.data() + start, m_text.data() + m_offset, value);
        if (res.ec != std::errc{} || !std::isfinite(value)) {
            Fail("number out of range");
        }
        return value;
    }

    JsonValue ParseValue(int depth) {
        if (depth >= 24) {
            Fail("nesting too deep");
        }
        const char ch = Peek();
        if (ch == '{') {
            ++m_offset;
            JsonValue::Object obj;
            if (!Take('}')) {
                do {
                    std::string key = ParseString();
                    Require(':');
                    obj.insert_or_assign(std::move(key), ParseValue(depth + 1));
                } while (Take(','));
                Require('}');
            }
            return JsonValue{std::move(obj)};
        }
        if (ch == '[') {
            ++m_offset;
            JsonValue::Array arr;
            if (!Take(']')) {
                do {
                    arr.push_back(ParseValue(depth + 1));
                } while (Take(','));
                Require(']');
            }
            return JsonValue{std::move(arr)};
        }
        if (ch == '"') {
            return JsonValue{ParseString()};
        }
        if (ch == '-' || (ch >= '0' && ch <= '9')) {
            return JsonValue{ParseNumber()};
        }
        if (Literal("true")) {
            return JsonValue{true};
        }
        if (Literal("false")) {
            return JsonValue{false};
        }
        if (Literal("null")) {
            return JsonValue{nullptr};
        }
        Fail("unexpected value");
    }

    std::string_view m_text;
    std::size_t m_offset = 0U;
};

const JsonValue* FindField(const JsonValue::Object& obj, std::string_view key) {
    const auto it = obj.find(key);
    return it == obj.end() ? nullptr : &it->second;
}

const JsonValue::Object& RequireObject(const JsonValue& v, const char* context) {
    if (const auto* obj = std::get_if<JsonValue::Object>(&v.data)) {
        return *obj;
    }
    throw std::runtime_error(std::string("Expected object for ") + context);
}

const JsonValue::Array& RequireArray(const JsonValue& v, const char* context) {
    if (const auto* arr = std::get_if<JsonValue::Array>(&v.data)) {
        return *arr;
    }
    throw std::runtime_error(std::string("Expected array for ") + context);
}

const std::string& RequireString(const JsonValue& v, const char* context) {
    if (const auto* s = std::get_if<std::string>(&v.data)) {
        return *s;
    }
    throw std::runtime_error(std::string("Expected string for ") + context);
}

float RequireFiniteFloat(const JsonValue& v, const char* context) {
    const auto* num = std::get_if<double>(&v.data);
    if (!num || !std::isfinite(*num)) {
        throw std::runtime_error(std::string("Expected finite number for ") + context);
    }
    return static_cast<float>(*num);
}

bool OptionalBool(const JsonValue::Object& obj, std::string_view key, bool fallback) {
    const JsonValue* v = FindField(obj, key);
    if (!v) {
        return fallback;
    }
    if (const auto* b = std::get_if<bool>(&v->data)) {
        return *b;
    }
    throw std::runtime_error(std::string("Expected boolean for ") + std::string(key));
}

float OptionalFloat(const JsonValue::Object& obj, std::string_view key, float fallback) {
    const JsonValue* v = FindField(obj, key);
    if (!v) {
        return fallback;
    }
    return RequireFiniteFloat(*v, std::string(key).c_str());
}

int OptionalInt(const JsonValue::Object& obj, std::string_view key, int fallback) {
    const JsonValue* v = FindField(obj, key);
    if (!v) {
        return fallback;
    }
    const float f = RequireFiniteFloat(*v, std::string(key).c_str());
    return static_cast<int>(std::lround(f));
}

std::string OptionalString(const JsonValue::Object& obj, std::string_view key, std::string_view fallback) {
    const JsonValue* v = FindField(obj, key);
    if (!v) {
        return std::string(fallback);
    }
    return RequireString(*v, std::string(key).c_str());
}

glm::vec3 ParseVec3(const JsonValue& v, const char* context) {
    const auto& arr = RequireArray(v, context);
    if (arr.size() != 3U) {
        throw std::runtime_error(std::string("Expected 3-element array for ") + context);
    }
    return {
        RequireFiniteFloat(arr[0], context),
        RequireFiniteFloat(arr[1], context),
        RequireFiniteFloat(arr[2], context),
    };
}

glm::vec3 OptionalVec3(const JsonValue::Object& obj, std::string_view key, const glm::vec3& fallback) {
    const JsonValue* v = FindField(obj, key);
    if (!v || std::holds_alternative<std::nullptr_t>(v->data)) {
        return fallback;
    }
    return ParseVec3(*v, std::string(key).c_str());
}

glm::vec3 ParseScale(const JsonValue::Object& obj) {
    const JsonValue* v = FindField(obj, "scale");
    if (!v) {
        return glm::vec3{1.0F};
    }
    glm::vec3 s{1.0F};
    if (const auto* scalar = std::get_if<double>(&v->data)) {
        if (!std::isfinite(*scalar)) {
            throw std::runtime_error("Non-finite scale");
        }
        s = glm::vec3{static_cast<float>(*scalar)};
    } else {
        s = ParseVec3(*v, "scale");
    }
    if (s.x <= 0.0F || s.y <= 0.0F || s.z <= 0.0F) {
        throw std::runtime_error("Backdrop instance scale must be positive");
    }
    return glm::clamp(s, glm::vec3{0.01F}, glm::vec3{200.0F});
}

BackdropAnchor ParseAnchor(std::string_view s) {
    if (s == "world") return BackdropAnchor::World;
    if (s == "board_center" || s.empty()) return BackdropAnchor::BoardCenter;
    if (s == "board_north") return BackdropAnchor::BoardNorth;
    if (s == "board_south") return BackdropAnchor::BoardSouth;
    if (s == "board_west") return BackdropAnchor::BoardWest;
    if (s == "board_east") return BackdropAnchor::BoardEast;
    if (s == "board_nw") return BackdropAnchor::BoardNorthWest;
    if (s == "board_ne") return BackdropAnchor::BoardNorthEast;
    if (s == "board_sw") return BackdropAnchor::BoardSouthWest;
    if (s == "board_se") return BackdropAnchor::BoardSouthEast;
    throw std::runtime_error("Unknown backdrop anchor: " + std::string(s));
}

BackdropPulseMode ParsePulseMode(std::string_view s) {
    if (s.empty() || s == "none") return BackdropPulseMode::None;
    if (s == "breathe") return BackdropPulseMode::Breathe;
    if (s == "neon_flicker") return BackdropPulseMode::NeonFlicker;
    if (s == "beacon_strobe") return BackdropPulseMode::BeaconStrobe;
    if (s == "marquee") return BackdropPulseMode::Marquee;
    throw std::runtime_error("Unknown backdrop pulseMode: " + std::string(s));
}

BackdropSpotSweepMode ParseSpotSweepMode(std::string_view s) {
    if (s.empty() || s == "sway") return BackdropSpotSweepMode::Sway;
    if (s == "rotate360") return BackdropSpotSweepMode::Rotate360;
    if (s == "static") return BackdropSpotSweepMode::Static;
    throw std::runtime_error("Unknown backdrop spotLight sweepMode: " + std::string(s));
}

BackdropWaterStyle ParseWaterStyle(std::string_view s) {
    if (s.empty() || s == "ocean") return BackdropWaterStyle::Ocean;
    if (s == "terrace_mirror") return BackdropWaterStyle::TerraceMirror;
    if (s == "frozen_ice") return BackdropWaterStyle::FrozenIce;
    throw std::runtime_error("Unknown backdrop waterStyle: " + std::string(s));
}

BackdropVeilStyle ParseVeilStyle(std::string_view s) {
    if (s.empty() || s == "cloud") return BackdropVeilStyle::Cloud;
    if (s == "aurora") return BackdropVeilStyle::Aurora;
    throw std::runtime_error("Unknown backdrop veilStyle: " + std::string(s));
}

BackdropHoloStyle ParseHoloStyle(std::string_view s) {
    if (s.empty() || s == "holo_ring") return BackdropHoloStyle::HoloRing;
    if (s == "glass_curtain") return BackdropHoloStyle::GlassCurtain;
    throw std::runtime_error("Unknown backdrop holoStyle: " + std::string(s));
}

BackdropStargateStyle ParseStargateStyle(std::string_view s) {
    if (s.empty() || s == "blackhole") return BackdropStargateStyle::BlackHole;
    if (s == "lonetrail_galaxy") return BackdropStargateStyle::LonetrailGalaxy;
    throw std::runtime_error("Unknown backdrop stargateStyle: " + std::string(s));
}

bool IsSafeRelativeAssetPath(const std::string& raw) {
    if (raw.empty() || raw.size() > 260U) {
        return false;
    }
    if (raw[0] == '/' || raw[0] == '\\' || raw.find(':') != std::string::npos) {
        return false;
    }
    const std::filesystem::path p(raw);
    if (p.is_absolute()) {
        return false;
    }
    for (const auto& part : p) {
        if (part == "..") {
            return false;
        }
    }
    return true;
}

} // namespace

std::string_view AtmospherePresetKey(AtmospherePreset preset) {
    switch (preset) {
        case AtmospherePreset::Legacy: return "legacy";
        case AtmospherePreset::ClearDaylight: return "clear_daylight";
        case AtmospherePreset::NeonRainNight: return "neon_rain_night";
        case AtmospherePreset::TidalDam: return "tidal_dam";
        case AtmospherePreset::FrozenTundra: return "frozen_tundra";
        case AtmospherePreset::DuskRuins: return "dusk_ruins";
    }
    return "legacy";
}

std::filesystem::path BackdropManifestPath(const std::filesystem::path& assetRoot, AtmospherePreset preset) {
    return assetRoot / "backdrops" / (std::string(AtmospherePresetKey(preset)) + ".json");
}

bool ParseBackdropManifestJson(std::string_view text, BackdropManifest& out, std::string* errorOut) {
    out = BackdropManifest{};
    if (text.size() > kMaxManifestBytes) {
        if (errorOut) {
            *errorOut = "Backdrop manifest exceeds 2 MiB size limit";
        }
        return false;
    }
    try {
        JsonParser parser(text);
        const JsonValue rootValue = parser.Parse();
        const auto& root = RequireObject(rootValue, "root");

        BackdropManifest parsed;
        parsed.version = OptionalInt(root, "version", 1);
        parsed.preset = OptionalString(root, "preset", "");

        std::unordered_map<std::string, int> assetMap;
        if (const JsonValue* assetsVal = FindField(root, "assets")) {
            const auto& assetsObj = RequireObject(*assetsVal, "assets");
            if (assetsObj.size() > kMaxBackdropAssets) {
                throw std::runtime_error("Backdrop manifest exceeds max asset count");
            }
            parsed.assets.reserve(assetsObj.size());
            for (const auto& [id, pathVal] : assetsObj) {
                if (id.empty()) {
                    throw std::runtime_error("Backdrop asset id cannot be empty");
                }
                const std::string& relPath = RequireString(pathVal, "assets entry");
                if (!IsSafeRelativeAssetPath(relPath)) {
                    throw std::runtime_error("Unsafe backdrop asset path: " + relPath);
                }
                const int idx = static_cast<int>(parsed.assets.size());
                parsed.assets.push_back(BackdropAssetEntry{id, relPath});
                assetMap.emplace(id, idx);
            }
        }

        if (const JsonValue* instVal = FindField(root, "instances")) {
            const auto& arr = RequireArray(*instVal, "instances");
            if (arr.size() > kMaxBackdropInstances) {
                throw std::runtime_error("Backdrop manifest exceeds max instance count");
            }
            parsed.instances.reserve(arr.size());
            for (const auto& itemVal : arr) {
                const auto& item = RequireObject(itemVal, "instance");
                BackdropInstanceSpec spec;
                const JsonValue* assetField = FindField(item, "asset");
                if (!assetField) {
                    throw std::runtime_error("Backdrop instance missing required 'asset' field");
                }
                spec.asset = RequireString(*assetField, "instance.asset");
                const auto assetIt = assetMap.find(spec.asset);
                if (assetIt == assetMap.end()) {
                    throw std::runtime_error("Backdrop instance references unknown asset: " + spec.asset);
                }
                spec.assetIndex = assetIt->second;
                spec.anchor = ParseAnchor(OptionalString(item, "anchor", "board_center"));
                spec.position = OptionalVec3(item, "position", glm::vec3{0.0F});
                spec.yawDegrees = OptionalFloat(item, "yawDegrees", 0.0F);
                spec.scale = ParseScale(item);
                spec.colorTint = glm::clamp(OptionalVec3(item, "colorTint", glm::vec3{1.0F}),
                                            glm::vec3{0.0F}, glm::vec3{4.0F});
                if (const JsonValue* emVal = FindField(item, "emissiveOverride");
                    emVal && !std::holds_alternative<std::nullptr_t>(emVal->data)) {
                    spec.hasEmissiveOverride = true;
                    spec.emissiveOverride = glm::clamp(ParseVec3(*emVal, "emissiveOverride"),
                                                       glm::vec3{0.0F}, glm::vec3{50.0F});
                }
                spec.pulseMode = ParsePulseMode(OptionalString(item, "pulseMode", "none"));
                spec.pulsePhase = OptionalFloat(item, "pulsePhase", 0.0F);
                spec.castShadow = OptionalBool(item, "castShadow", false);
                spec.vxgiProxy = OptionalBool(item, "vxgiProxy", false);
                spec.vxgiEmissive = std::clamp(OptionalFloat(item, "vxgiEmissive", 0.0F), 0.0F, 50.0F);
                spec.waterSurface = OptionalBool(item, "waterSurface", false);
                spec.waterStyle = ParseWaterStyle(OptionalString(item, "waterStyle", "ocean"));
                spec.foliageSurface = OptionalBool(item, "foliageSurface", false);
                spec.inkPeakSurface = OptionalBool(item, "inkPeakSurface", false);
                spec.cloudVeilSurface = OptionalBool(item, "cloudVeilSurface", false);
                spec.stargateSurface = OptionalBool(item, "stargateSurface", false);
                spec.stargateStyle = ParseStargateStyle(OptionalString(item, "stargateStyle", "blackhole"));
                spec.veilStyle = ParseVeilStyle(OptionalString(item, "veilStyle", "cloud"));
                spec.hologramSurface = OptionalBool(item, "hologramSurface", false);
                spec.holoStyle = ParseHoloStyle(OptionalString(item, "holoStyle", "holo_ring"));
                parsed.instances.push_back(std::move(spec));
            }
        }

        if (const JsonValue* areaVal = FindField(root, "areaLights")) {
            const auto& arr = RequireArray(*areaVal, "areaLights");
            if (arr.size() > kMaxBackdropLights) {
                throw std::runtime_error("Backdrop manifest exceeds max areaLights count");
            }
            parsed.areaLights.reserve(arr.size());
            for (const auto& itemVal : arr) {
                const auto& item = RequireObject(itemVal, "areaLight");
                BackdropAreaLightSpec light;
                light.id = OptionalString(item, "id", "");
                light.anchor = ParseAnchor(OptionalString(item, "anchor", "board_center"));
                light.center = OptionalVec3(item, "center", glm::vec3{0.0F});
                light.halfWidth = OptionalVec3(item, "halfWidth", glm::vec3{1.0F, 0.0F, 0.0F});
                light.halfHeight = OptionalVec3(item, "halfHeight", glm::vec3{0.0F, 1.0F, 0.0F});
                if (glm::length(light.halfWidth) < 1e-4F || glm::length(light.halfHeight) < 1e-4F) {
                    throw std::runtime_error("Backdrop areaLight halfWidth/halfHeight must be non-zero");
                }
                light.color = glm::clamp(OptionalVec3(item, "color", glm::vec3{1.0F}),
                                         glm::vec3{0.0F}, glm::vec3{10.0F});
                light.intensity = std::clamp(OptionalFloat(item, "intensity", 1.0F), 0.0F, 500.0F);
                light.range = std::clamp(OptionalFloat(item, "range", 12.0F), 0.25F, 200.0F);
                light.priority = OptionalInt(item, "priority", 0);
                light.twoSided = OptionalBool(item, "twoSided", false);
                light.pulseMode = ParsePulseMode(OptionalString(item, "pulseMode", "none"));
                light.pulsePhase = OptionalFloat(item, "pulsePhase", 0.0F);
                parsed.areaLights.push_back(std::move(light));
            }
        }

        if (const JsonValue* spotVal = FindField(root, "spotLights")) {
            const auto& arr = RequireArray(*spotVal, "spotLights");
            if (arr.size() > kMaxBackdropLights) {
                throw std::runtime_error("Backdrop manifest exceeds max spotLights count");
            }
            parsed.spotLights.reserve(arr.size());
            for (const auto& itemVal : arr) {
                const auto& item = RequireObject(itemVal, "spotLight");
                BackdropSpotLightSpec light;
                light.id = OptionalString(item, "id", "");
                light.anchor = ParseAnchor(OptionalString(item, "anchor", "board_center"));
                light.position = OptionalVec3(item, "position", glm::vec3{0.0F});
                const glm::vec3 rawDir = OptionalVec3(item, "direction", glm::vec3{0.0F, -1.0F, 0.0F});
                const float len = glm::length(rawDir);
                if (len < 1e-4F) {
                    throw std::runtime_error("Backdrop spotLight direction cannot be zero");
                }
                light.direction = rawDir / len;
                light.color = glm::clamp(OptionalVec3(item, "color", glm::vec3{1.0F}),
                                         glm::vec3{0.0F}, glm::vec3{10.0F});
                light.intensity = std::clamp(OptionalFloat(item, "intensity", 1.0F), 0.0F, 500.0F);
                light.range = std::clamp(OptionalFloat(item, "range", 20.0F), 0.25F, 200.0F);
                light.innerConeDegrees = std::clamp(OptionalFloat(item, "innerConeDegrees", 18.0F), 1.0F, 88.0F);
                light.outerConeDegrees = std::clamp(OptionalFloat(item, "outerConeDegrees", 32.0F),
                                                    light.innerConeDegrees, 89.0F);
                light.castShadow = OptionalBool(item, "castShadow", false);
                light.priority = OptionalInt(item, "priority", 0);
                light.sweepMode = ParseSpotSweepMode(OptionalString(item, "sweepMode", "sway"));
                light.sweepSpeed = std::clamp(OptionalFloat(item, "sweepSpeed", 1.0F), -20.0F, 20.0F);
                light.sweepPhase = OptionalFloat(item, "sweepPhase", 0.0F);
                light.emitterOffset = std::clamp(OptionalFloat(item, "emitterOffset", 0.0F), 0.0F, 12.0F);
                parsed.spotLights.push_back(std::move(light));
            }
        }

        if (const JsonValue* pointVal = FindField(root, "pointLights")) {
            const auto& arr = RequireArray(*pointVal, "pointLights");
            if (arr.size() > kMaxBackdropLights) {
                throw std::runtime_error("Backdrop manifest exceeds max pointLights count");
            }
            parsed.pointLights.reserve(arr.size());
            for (const auto& itemVal : arr) {
                const auto& item = RequireObject(itemVal, "pointLight");
                BackdropPointLightSpec light;
                light.id = OptionalString(item, "id", "");
                light.anchor = ParseAnchor(OptionalString(item, "anchor", "board_center"));
                light.position = OptionalVec3(item, "position", glm::vec3{0.0F});
                light.color = glm::clamp(OptionalVec3(item, "color", glm::vec3{1.0F}),
                                         glm::vec3{0.0F}, glm::vec3{10.0F});
                light.intensity = std::clamp(OptionalFloat(item, "intensity", 1.0F), 0.0F, 500.0F);
                light.range = std::clamp(OptionalFloat(item, "range", 10.0F), 0.25F, 200.0F);
                light.priority = OptionalInt(item, "priority", 0);
                light.pulseMode = ParsePulseMode(OptionalString(item, "pulseMode", "none"));
                light.pulsePhase = OptionalFloat(item, "pulsePhase", 0.0F);
                parsed.pointLights.push_back(std::move(light));
            }
        }

        out = std::move(parsed);
        return true;
    } catch (const std::exception& ex) {
        if (errorOut) {
            *errorOut = ex.what();
        }
        out = BackdropManifest{};
        return false;
    }
}

bool LoadBackdropManifestFile(const std::filesystem::path& path, BackdropManifest& out,
                              bool* foundOut, std::string* errorOut) {
    out = BackdropManifest{};
    if (foundOut) {
        *foundOut = false;
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) {
        return true; // Missing manifest is a normal graceful fallback.
    }
    const auto fileSize = std::filesystem::file_size(path, ec);
    if (ec || fileSize > kMaxManifestBytes) {
        if (errorOut) {
            *errorOut = "Backdrop manifest file unreadable or exceeds 2 MiB: " + path.u8string();
        }
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        if (errorOut) {
            *errorOut = "Failed to open backdrop manifest: " + path.u8string();
        }
        return false;
    }
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (foundOut) {
        *foundOut = true;
    }
    return ParseBackdropManifestJson(text, out, errorOut);
}

glm::vec3 ResolveBackdropAnchorOrigin(const MapGrid& grid, BackdropAnchor anchor) {
    const glm::vec3 min = grid.Min();
    const glm::vec3 max = grid.Max();
    const float cx = (min.x + max.x) * 0.5F;
    const float cz = (min.z + max.z) * 0.5F;
    switch (anchor) {
        case BackdropAnchor::World: return {0.0F, 0.0F, 0.0F};
        case BackdropAnchor::BoardCenter: return {cx, 0.0F, cz};
        case BackdropAnchor::BoardNorth: return {cx, 0.0F, min.z};
        case BackdropAnchor::BoardSouth: return {cx, 0.0F, max.z};
        case BackdropAnchor::BoardWest: return {min.x, 0.0F, cz};
        case BackdropAnchor::BoardEast: return {max.x, 0.0F, cz};
        case BackdropAnchor::BoardNorthWest: return {min.x, 0.0F, min.z};
        case BackdropAnchor::BoardNorthEast: return {max.x, 0.0F, min.z};
        case BackdropAnchor::BoardSouthWest: return {min.x, 0.0F, max.z};
        case BackdropAnchor::BoardSouthEast: return {max.x, 0.0F, max.z};
    }
    return {cx, 0.0F, cz};
}

glm::vec3 ResolveBackdropPosition(const MapGrid& grid, BackdropAnchor anchor, const glm::vec3& localPos) {
    return ResolveBackdropAnchorOrigin(grid, anchor) + localPos;
}

glm::mat4 BuildBackdropModelMatrix(const MapGrid& grid, const BackdropInstanceSpec& spec) {
    const glm::vec3 worldPos = ResolveBackdropPosition(grid, spec.anchor, spec.position);
    glm::mat4 model = glm::translate(glm::mat4{1.0F}, worldPos);
    if (std::abs(spec.yawDegrees) > 1e-6F) {
        model = glm::rotate(model, glm::radians(spec.yawDegrees), glm::vec3{0.0F, 1.0F, 0.0F});
    }
    if (spec.scale != glm::vec3{1.0F}) {
        model = glm::scale(model, spec.scale);
    }
    return model;
}

float EvaluateBackdropPulse(BackdropPulseMode mode, float animationTime, float phase) {
    const float t = animationTime + phase;
    switch (mode) {
        case BackdropPulseMode::None:
            return 1.0F;
        case BackdropPulseMode::Breathe:
            return 0.80F + 0.20F * std::sin(t * 1.65F);
        case BackdropPulseMode::NeonFlicker: {
            // Deterministic fluorescent neon buzz with occasional gentle micro-dip.
            const float hum = 0.94F + 0.06F * std::sin(t * 11.3F);
            const float dipWave = std::sin(t * 2.1F) * std::sin(t * 7.7F + 0.8F);
            const float dip = dipWave > 0.88F ? (1.0F - (dipWave - 0.88F) * 3.2F) : 1.0F;
            return std::clamp(hum * dip, 0.55F, 1.05F);
        }
        case BackdropPulseMode::BeaconStrobe: {
            const float s = std::max(0.0F, std::sin(t * 2.4F));
            const float p2 = s * s;
            const float p4 = p2 * p2;
            return 0.16F + 1.34F * (p4 * p4);
        }
        case BackdropPulseMode::Marquee: {
            const float wave = 0.5F + 0.5F * std::sin(t * 3.2F);
            return 0.68F + 0.42F * wave;
        }
    }
    return 1.0F;
}

glm::vec3 EvaluateBackdropSpotDirection(const glm::vec3& baseDirection, float animationTime, int lightIndex,
                                        BackdropSpotSweepMode sweepMode, float sweepSpeed, float sweepPhase) {
    const float baseLen = glm::length(baseDirection);
    const glm::vec3 base = baseLen > 1e-5F ? (baseDirection / baseLen) : glm::vec3{0.0F, -1.0F, 0.0F};
    if (sweepMode == BackdropSpotSweepMode::Static) {
        return base;
    }
    if (sweepMode == BackdropSpotSweepMode::Rotate360) {
        constexpr float kBaseRotateRadPerSec = 0.38F;
        const float angle = animationTime * (kBaseRotateRadPerSec * sweepSpeed) + sweepPhase;
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        const glm::vec3 dir{
            base.x * c + base.z * s,
            base.y,
            -base.x * s + base.z * c,
        };
        const float len = glm::length(dir);
        return len > 1e-5F ? (dir / len) : base;
    }
    const float idx = static_cast<float>(lightIndex);
    const float t = animationTime * sweepSpeed;
    const float yawAngle = glm::radians(16.0F) * std::sin(t * (0.32F + 0.07F * idx) + idx * 2.1F + sweepPhase);
    const float pitchDelta = 0.065F * std::cos(t * (0.21F + 0.05F * idx) + idx * 1.3F + sweepPhase);
    const float c = std::cos(yawAngle);
    const float s = std::sin(yawAngle);
    glm::vec3 dir{
        base.x * c + base.z * s,
        base.y + pitchDelta,
        -base.x * s + base.z * c,
    };
    if (base.y < -0.15F) {
        dir.y = std::clamp(dir.y, -0.96F, -0.22F);
    }
    const float len = glm::length(dir);
    return len > 1e-5F ? (dir / len) : base;
}
