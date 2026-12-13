#include "LevelJson.h"

#include "RouteField.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <iterator>
#include <limits>
#include <locale>
#include <sstream>
#include <map>
#include <stdexcept>
#include <type_traits>
#include <variant>

namespace {

constexpr std::string_view kScenePropKeys[]{
    "searchlight", "container", "barricade", "originium_crystal", "ice_crystal", "boulder_cluster", "beacon_tower"};
constexpr std::string_view kSurfaceDecalKeys[]{
    "hazard_stripe", "crack", "scorch_crater", "originium_mark", "tactical_arrow"};
constexpr std::string_view kAtmospherePresetKeys[]{
    "legacy", "clear_daylight", "neon_rain_night", "tidal_dam", "frozen_tundra", "dusk_ruins"};

struct Json {
    using Array = std::vector<Json>;
    using Object = std::map<std::string, Json, std::less<>>;
    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> value;
};

class Parser {
public:
    explicit Parser(std::string_view text) : m_text(text) {
        if (m_text.substr(0, 3) == "\xEF\xBB\xBF") m_offset = 3;
    }

    Json Parse() {
        auto value = ParseValue(0);
        if (Peek() != '\0' || m_offset != m_text.size()) Fail("trailing content");
        return value;
    }

private:
    [[noreturn]] void Fail(const char* message) const {
        throw std::runtime_error("JSON byte " + std::to_string(m_offset + 1) + ": " + message);
    }

    char Peek() {
        while (m_offset < m_text.size() &&
               std::string_view{" \t\r\n"}.find(m_text[m_offset]) != std::string_view::npos) ++m_offset;
        return m_offset < m_text.size() ? m_text[m_offset] : '\0';
    }

    bool Take(char ch) {
        if (Peek() != ch || m_offset == m_text.size()) return false;
        ++m_offset;
        return true;
    }

    void Require(char ch) {
        if (!Take(ch)) Fail("unexpected token");
    }

    bool Literal(std::string_view token) {
        if (m_text.substr(m_offset, token.size()) != token) return false;
        m_offset += token.size();
        return true;
    }

    char Next() {
        if (m_offset == m_text.size()) Fail("unexpected end of input");
        return m_text[m_offset++];
    }

    unsigned HexCode() {
        unsigned code = 0;
        for (int digit = 0; digit < 4; ++digit) {
            const char c = Next();
            const auto value = std::string_view{"0123456789abcdef"}.find(
                c >= 'A' && c <= 'F' ? static_cast<char>(c + ('a' - 'A')) : c);
            if (value == std::string_view::npos) Fail("invalid Unicode escape");
            code = code * 16 + static_cast<unsigned>(value);
        }
        return code;
    }

    void Unicode(std::string& out) {
        unsigned code = HexCode();
        if (code >= 0xD800 && code <= 0xDBFF) {
            if (Next() != '\\' || Next() != 'u') Fail("missing low surrogate");
            const unsigned low = HexCode();
            if (low < 0xDC00 || low > 0xDFFF) Fail("invalid low surrogate");
            code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
        } else if (code >= 0xDC00 && code <= 0xDFFF) {
            Fail("unexpected low surrogate");
        }
        if (code < 0x80) {
            out += static_cast<char>(code);
        } else {
            const int extra = code < 0x800 ? 1 : code < 0x10000 ? 2 : 3;
            constexpr unsigned prefixes[]{0, 0xC0, 0xE0, 0xF0};
            out += static_cast<char>(prefixes[extra] | (code >> (6 * extra)));
            for (int shift = 6 * (extra - 1); shift >= 0; shift -= 6) {
                out += static_cast<char>(0x80 | ((code >> shift) & 0x3F));
            }
        }
    }

    std::string String() {
        Require('"');
        std::string out;
        for (char ch = Next(); ch != '"'; ch = Next()) {
            if (static_cast<unsigned char>(ch) < 0x20) Fail("control character in string");
            if (ch != '\\') {
                out += ch;
                continue;
            }
            const char escaped = Next();
            if (escaped == 'u') {
                Unicode(out);
                continue;
            }
            const auto code = std::string_view{"\"\\/bfnrt"}.find(escaped);
            if (code == std::string_view::npos) Fail("invalid string escape");
            out += std::string_view{"\"\\/\b\f\n\r\t"}[code];
        }
        return out;
    }

    void Digits() {
        const auto begin = m_offset;
        while (m_offset < m_text.size() && m_text[m_offset] >= '0' && m_text[m_offset] <= '9') ++m_offset;
        if (m_offset == begin) Fail("expected number");
    }

    double Number() {
        const auto begin = m_offset;
        if (m_text[m_offset] == '-') ++m_offset;
        if (!Literal("0")) Digits();
        if (Literal(".")) Digits();
        if (Literal("e") || Literal("E")) {
            if (!Literal("+")) Literal("-");
            Digits();
        }
        double value = 0;
        const auto result = std::from_chars(m_text.data() + begin, m_text.data() + m_offset, value);
        if (result.ec != std::errc{} || !std::isfinite(value)) Fail("number out of range");
        return value;
    }

    Json ParseValue(int depth) {
        if (depth >= 20) Fail("nesting too deep");
        const char token = Peek();
        if (token == '{') {
            ++m_offset;
            Json::Object object;
            if (!Take('}')) {
                do {
                    auto key = String();
                    Require(':');
                    if (!object.emplace(std::move(key), ParseValue(depth + 1)).second) Fail("duplicate key");
                } while (Take(','));
                Require('}');
            }
            return {std::move(object)};
        }
        if (token == '[') {
            ++m_offset;
            Json::Array array;
            if (!Take(']')) {
                do { array.push_back(ParseValue(depth + 1)); } while (Take(','));
                Require(']');
            }
            return {std::move(array)};
        }
        if (token == '"') return {String()};
        if (Literal("true")) return {true};
        if (Literal("false")) return {false};
        if (Literal("null")) return {nullptr};
        if (token == '-' || (token >= '0' && token <= '9')) return {Number()};
        Fail("expected JSON value");
    }

    std::string_view m_text;
    std::size_t m_offset = 0;
};

[[noreturn]] void Invalid(std::string_view field, const char* reason) {
    throw std::runtime_error(std::string(field) + ": " + reason);
}

template <typename T>
const T& As(const Json& value, std::string_view field) {
    const auto* v = std::get_if<T>(&value.value);
    if (!v) Invalid(field, "unexpected type");
    return *v;
}

const Json& Field(const Json& object, std::string_view name) {
    const auto& fields = As<Json::Object>(object, name);
    const auto found = fields.find(name);
    if (found == fields.end()) Invalid(name, "missing field");
    return found->second;
}

const Json* OptionalField(const Json& object, std::string_view name) {
    const auto& fields = As<Json::Object>(object, name);
    const auto found = fields.find(name);
    return found == fields.end() ? nullptr : &found->second;
}

const Json::Array& Array(const Json& object, std::string_view field, std::size_t size) {
    const auto& values = As<Json::Array>(object, field);
    if (values.size() != size) Invalid(field, "incorrect array length");
    return values;
}

float Scalar(const Json& value, std::string_view field, double min, double max) {
    const auto number = As<double>(value, field);
    if (number < min || number > max) Invalid(field, "number outside allowed range");
    return static_cast<float>(number);
}

int Integer(const Json& value, std::string_view field, int min, int max) {
    const auto number = As<double>(value, field);
    if (number < min || number > max || std::trunc(number) != number) Invalid(field, "invalid integer");
    return static_cast<int>(number);
}

template <typename Enum, std::size_t N>
Enum Choice(const Json& value, std::string_view field, const std::string_view (&names)[N]) {
    const auto& name = As<std::string>(value, field);
    const auto found = std::find(std::begin(names), std::end(names), name);
    if (found == std::end(names)) Invalid(field, "unknown value");
    return static_cast<Enum>(found - std::begin(names));
}

TileCoord Cell(const Json& value, std::string_view field, const MapGrid& grid) {
    const auto& xy = Array(value, field, 2);
    return {Integer(xy[0], field, 0, grid.CellsX() - 1), Integer(xy[1], field, 0, grid.CellsZ() - 1)};
}

template<class Id, class Key>
Id CatalogId(const Json& value, std::string_view field, Key key) {
    const auto& text = As<std::string>(value, field);
    for (int i = 0; i < static_cast<int>(Id::Count); ++i) {
        const auto id = static_cast<Id>(i);
        if (key(id) == text) return id;
    }
    Invalid(field, "unknown catalog identity");
}

glm::vec3 Color(const Json& value) {
    const auto& v = Array(value, "color", 3);
    return {Scalar(v[0], "color", 0, 1), Scalar(v[1], "color", 0, 1), Scalar(v[2], "color", 0, 1)};
}

} // namespace

std::filesystem::path LevelJsonPath(const std::filesystem::path& directory, LevelId level) {
    return directory / (level == LevelId::Classic ? "classic.json" : "fungi_dam.json");
}

std::filesystem::path CustomLevelsDirectory(const std::filesystem::path& directory) {
    return directory / "custom";
}

std::filesystem::path AutosavePath(const std::filesystem::path& directory) {
    return CustomLevelsDirectory(directory) / ".autosave.json";
}

constexpr std::uintmax_t kMaxLevelJsonBytes = 1024 * 1024;

std::optional<std::string> ReadLevelJson(const std::filesystem::path& file) {
    std::error_code error;
    const auto size = std::filesystem::file_size(file, error);
    if (error == std::errc::no_such_file_or_directory) return std::nullopt;
    if (error || size > kMaxLevelJsonBytes) throw std::runtime_error("Cannot read level file: " + file.u8string());
    std::ifstream input(file, std::ios::binary);
    std::string text(static_cast<std::size_t>(size), '\0');
    if (!input.read(text.data(), static_cast<std::streamsize>(text.size())) ||
        input.peek() != std::char_traits<char>::eof() || input.bad()) {
        throw std::runtime_error("Cannot read complete level file: " + file.u8string());
    }
    return text;
}

LevelData ParseLevelJson(std::string_view text, LevelId expected, bool requireConnected) {

    constexpr std::string_view kinds[]{"ground", "build", "path", "start", "goal", "obstacle", "pit",
                                       "void", "fence", "no_deploy_ground", "no_deploy_high"};
    constexpr std::string_view effects[]{"none", "originium", "heal", "haste"};
    constexpr std::string_view facings[]{"north", "east", "south", "west"};
    constexpr std::string_view fungiKinds[]{"jelly", "stained_glass", "cluster"};
    constexpr std::string_view environments[]{"normal", "tide", "darkness", "freeze", "originium_storm"};
    constexpr std::string_view visualVariants[]{"red_monster", "fur_monster", "pink_sheep", "lamb"};
    constexpr std::string_view spawnTypes[]{"ground", "air", "airdrop"};
    constexpr std::string_view pathModes[]{"flow_field", "waypoints"};
    constexpr std::string_view triggerTypes[]{"after_time", "previous_wave_cleared", "remaining_at_most",
                                              "target_defeated", "obstacle_destroyed"};
    constexpr std::string_view iconKinds[]{"auto", "infantry", "heavy", "flying", "caster", "elite"};
    constexpr std::string_view enemyTiers[]{"normal", "elite", "boss"};
    constexpr std::string_view deathrattleKinds[]{"none", "split", "explode"};
    constexpr std::string_view totemAuraKinds[]{"none", "haste", "stealth", "deflect"};
    const auto root = Parser(text).Parse();
    const int cols = Integer(Field(root, "cols"), "cols", 6, 32);
    const int rowsCount = Integer(Field(root, "rows"), "rows", 6, 24);
    LevelData level{LevelConfig{}, MapGrid{cols, rowsCount, 1.0F}};
    auto& cfg = level.config;
    auto& grid = level.grid;
    const auto& id = As<std::string>(Field(root, "id"), "id");
    if (id == "classic") cfg.id = LevelId::Classic;
    else if (id == "fungi_dam") cfg.id = LevelId::FungiOldDam;
    else {
        cfg.id = expected == LevelId::Builtin ? LevelId::Builtin : LevelId::Custom;
        cfg.customId = CustomLevelKey(id);
        if (cfg.customId != id) Invalid("id", "expected a lowercase custom filename stem");
    }
    if (cfg.id != expected) Invalid("id", "does not match requested level");
    cfg.name = As<std::string>(Field(root, "name"), "name");
    if (cfg.name.empty()) Invalid("name", "must not be empty");
    if (const auto* displayField = OptionalField(root, "displayName")) {
        cfg.displayName = As<std::string>(*displayField, "displayName");
    } else if (cfg.id == LevelId::Classic) {
        cfg.displayName = "经典试验场";
    } else if (cfg.id == LevelId::FungiOldDam) {
        cfg.displayName = "灰蕈旧水坝";
    } else {
        cfg.displayName = cfg.name;
    }
    if (const auto* costField = OptionalField(root, "initialCost")) {
        cfg.initialCost = Integer(*costField, "initialCost", 0, 99);
    } else {
        cfg.initialCost = 10;
    }
    if (const auto* hpField = OptionalField(root, "initialBaseHp")) {
        cfg.initialBaseHp = Integer(*hpField, "initialBaseHp", 1, 999);
    } else {
        cfg.initialBaseHp = (cfg.id == LevelId::Classic || cfg.id == LevelId::FungiOldDam) ? 50 : 30;
    }
    cfg.entryCell = kInvalidCell;
    cfg.goalCell = kInvalidCell;
    const auto* entryField = OptionalField(root, "entryCell");
    const auto* goalField = OptionalField(root, "goalCell");
    if (entryField) cfg.entryCell = Cell(*entryField, "entryCell", grid);
    if (goalField) cfg.goalCell = Cell(*goalField, "goalCell", grid);
    const auto& rows = Array(Field(root, "tiles"), "tiles", static_cast<std::size_t>(grid.CellsZ()));
    std::vector<TileCoord> tileStarts;
    std::vector<TileCoord> tileGoals;
    for (int z = 0; z < grid.CellsZ(); ++z) {
        const auto& row = Array(rows[static_cast<std::size_t>(z)], "tile row", static_cast<std::size_t>(grid.CellsX()));
        for (int x = 0; x < grid.CellsX(); ++x) {
            const auto& tile = row[static_cast<std::size_t>(x)];
            const auto kind = Choice<TileKind>(Field(tile, "kind"), "kind", kinds);
            if (kind == TileKind::Start) tileStarts.push_back({x, z});
            if (kind == TileKind::Goal) tileGoals.push_back({x, z});
            grid.SetTile({x, z}, {kind, Scalar(Field(tile, "height"), "height", -16, 16),
                                 As<bool>(Field(tile, "boxAllowed"), "boxAllowed"),
                                 Choice<TileEffect>(Field(tile, "effect"), "effect", effects)});
        }
    }
    const auto loadOptionalCells = [&](std::string_view name, std::vector<TileCoord>& cells) -> bool {
        const auto* field = OptionalField(root, name);
        if (!field) return false;
        for (const auto& value : As<Json::Array>(*field, name)) {
            const auto cell = Cell(value, name, grid);
            if (std::find(cells.begin(), cells.end(), cell) != cells.end()) Invalid(name, "duplicate cell");
            cells.push_back(cell);
        }
        return true;
    };
    const bool hasGroundSpawnsField = loadOptionalCells("groundSpawns", cfg.groundSpawns);
    loadOptionalCells("airSpawns", cfg.airSpawns);
    const bool hasGoalsField = loadOptionalCells("goals", cfg.goals);

    const auto validateMarkers = [&](bool explicitList, const auto& legacyTiles, auto& cells,
                                     auto acceptsKind, std::string_view field) {
        if (!explicitList) {
            cells = legacyTiles;
            return;
        }
        for (const auto cell : legacyTiles) {
            if (std::find(cells.begin(), cells.end(), cell) == cells.end()) {
                Invalid(field, "must include all legacy marker tiles");
            }
        }
        for (const auto cell : cells) {
            if (!acceptsKind(grid.At(cell).kind)) Invalid(field, "invalid marker terrain");
        }
    };
    validateMarkers(hasGroundSpawnsField, tileStarts, cfg.groundSpawns, CanPlaceGroundSpawn, "groundSpawns");
    validateMarkers(hasGoalsField, tileGoals, cfg.goals, CanPlaceGoal, "goals");
    for (const auto cell : cfg.goals) {
        if (std::find(cfg.groundSpawns.begin(), cfg.groundSpawns.end(), cell) != cfg.groundSpawns.end()) {
            Invalid("goals", "goal cannot share a ground spawn cell");
        }
    }
    for (const auto cell : cfg.airSpawns) {
        if (grid.At(cell).kind == TileKind::Goal ||
            std::find(cfg.goals.begin(), cfg.goals.end(), cell) != cfg.goals.end()) {
            Invalid("airSpawns", "air spawn cannot share a goal cell");
        }
    }
    const bool enforcePlayable = requireConnected && cfg.id != LevelId::Custom;
    if (enforcePlayable) {
        if (cfg.goals.empty()) {
            Invalid("tiles", "level must define at least one goal");
        }
        if (cfg.groundSpawns.empty() && cfg.airSpawns.empty()) {
            Invalid("tiles", "level must define at least one ground or air spawn");
        }
    }
    if (!hasGroundSpawnsField && !hasGoalsField && cfg.airSpawns.empty()) {
        if (cfg.groundSpawns.size() == 1 && entryField && cfg.groundSpawns.front() != cfg.entryCell) {
            Invalid("tiles", "entry and goal markers must match");
        }
        if (cfg.goals.size() == 1 && goalField && cfg.goals.front() != cfg.goalCell) {
            Invalid("tiles", "entry and goal markers must match");
        }
    }
    cfg.entryCell = !cfg.groundSpawns.empty() ? cfg.groundSpawns.front()
                  : (!cfg.airSpawns.empty() ? cfg.airSpawns.front() : kInvalidCell);
    cfg.goalCell = !cfg.goals.empty() ? cfg.goals.front() : kInvalidCell;

    const auto loadCells = [&](std::string_view name, std::vector<TileCoord>& cells) {
        for (const auto& value : As<Json::Array>(Field(root, name), name)) {
            const auto cell = Cell(value, name, grid);
            if (std::find(cells.begin(), cells.end(), cell) != cells.end()) Invalid(name, "duplicate cell");
            cells.push_back(cell);
        }
    };
    for (const auto& value : As<Json::Array>(Field(root, "pillars"), "pillars")) {
        TileCoord cell{};
        float yawDeg = 0.0F;
        if (std::holds_alternative<Json::Object>(value.value)) {
            cell = Cell(Field(value, "cell"), "pillars.cell", grid);
            if (const auto* yawField = OptionalField(value, "yawDegrees")) {
                yawDeg = Scalar(*yawField, "pillars.yawDegrees", -3600, 3600);
            }
        } else {
            cell = Cell(value, "pillars", grid);
        }
        if (std::find(cfg.pillarCells.begin(), cfg.pillarCells.end(), cell) != cfg.pillarCells.end()) {
            Invalid("pillars", "duplicate cell");
        }
        cfg.pillarCells.push_back(cell);
        cfg.pillarYawDegrees.push_back(yawDeg);
    }
    if (const auto* pillarYaws = OptionalField(root, "pillarYawDegrees")) {
        const auto& arr = As<Json::Array>(*pillarYaws, "pillarYawDegrees");
        for (std::size_t i = 0; i < std::min(arr.size(), cfg.pillarYawDegrees.size()); ++i) {
            cfg.pillarYawDegrees[i] = Scalar(arr[i], "pillarYawDegrees", -3600, 3600);
        }
    }
    cfg.SyncPillarYaws();
    if (const auto* rocks = OptionalField(root, "breachableRocks")) {
        for (const auto& value : As<Json::Array>(*rocks, "breachableRocks")) {
            BreachableRockSpec rock;
            rock.cell = Cell(Field(value, "cell"), "breachableRocks.cell", grid);
            if (const auto* hp = OptionalField(value, "maxHp"))
                rock.maxHp = Integer(*hp, "breachableRocks.maxHp", 1, 9999);
            cfg.breachableRocks.push_back(rock);
        }
    }
    loadCells("resonanceSeeds", cfg.resonanceSeeds);
    const auto& springs = As<Json::Array>(Field(root, "springs"), "springs");
    if (springs.size() > cfg.springCells.size()) Invalid("springs", "at most two spring cells are supported");
    for (std::size_t i = 0; i < springs.size(); ++i) cfg.springCells[i] = Cell(springs[i], "springs", grid);
    for (const auto& portal : As<Json::Array>(Field(root, "portals"), "portals")) {
        if (cfg.portals.size() >= static_cast<std::size_t>(kMaxPortalPairs)) {
            Invalid("portals", "at most eight portal pairs are supported");
        }
        PortalPair pair;
        pair.id = Integer(Field(portal, "id"), "portal id", 0, kMaxPortalPairs - 1);
        pair.entryCell = Cell(Field(portal, "entryCell"), "entryCell", grid);
        pair.exitCell = Cell(Field(portal, "exitCell"), "exitCell", grid);
        pair.entryFacing = Choice<Facing>(Field(portal, "entryFacing"), "entryFacing", facings);
        pair.exitFacing = Choice<Facing>(Field(portal, "exitFacing"), "exitFacing", facings);
        // Backward compatible optional color: legacy JSON without "color" receives the
        // palette hue for its pair index, while explicit RGB values round-trip verbatim.
        if (const auto* colorField = OptionalField(portal, "color")) {
            pair.color = Color(*colorField);
        } else {
            pair.color = DefaultPortalColor(pair.id);
        }
        if (pair.entryCell == pair.exitCell || !IsGroundWalkable(grid.At(pair.entryCell).kind) ||
            !IsGroundWalkable(grid.At(pair.exitCell).kind)) Invalid("portals", "endpoints must be distinct route cells");
        for (const auto& other : cfg.portals) {
            if (other.id == pair.id || other.entryCell == pair.entryCell || other.entryCell == pair.exitCell ||
                other.exitCell == pair.entryCell || other.exitCell == pair.exitCell) Invalid("portals", "duplicate endpoint or id");
        }
        cfg.portals.push_back(pair);
    }
    for (const auto& prop : As<Json::Array>(Field(root, "fungiProps"), "fungiProps")) {
        const auto& offset = Array(Field(prop, "offsetXZ"), "offsetXZ", 2);
        const auto* yawDegField = OptionalField(prop, "yawDegrees");
        const auto* yawRadField = OptionalField(prop, "yawRad");
        float yawRad = 0.0F;
        if (yawRadField) {
            yawRad = Scalar(*yawRadField, "yawRad", -100, 100);
            if (yawDegField) {
                const float degRad = glm::radians(Scalar(*yawDegField, "yawDegrees", -3600, 3600));
                const float diff = std::fmod(std::abs(degRad - yawRad), 6.2831853F);
                if (std::min(diff, 6.2831853F - diff) > 1e-3F) {
                    yawRad = degRad;
                }
            }
        } else if (yawDegField) {
            yawRad = glm::radians(Scalar(*yawDegField, "yawDegrees", -3600, 3600));
        }
        cfg.fungiProps.push_back({
            Choice<FungiKind>(Field(prop, "kind"), "fungi kind", fungiKinds), Cell(Field(prop, "cell"), "cell", grid),
            {Scalar(offset[0], "offsetX", -1, 1), Scalar(offset[1], "offsetZ", -1, 1)},
            Scalar(Field(prop, "scale"), "scale", 0.001, 16), yawRad,
            Color(Field(prop, "color")), As<bool>(Field(prop, "emitPointLight"), "emitPointLight")});
    }
    const auto loadDecorations = [&](std::string_view key, auto& items, const auto& names) {
        if (const auto* list = OptionalField(root, key)) {
            for (const auto& value : As<Json::Array>(*list, key)) {
                typename std::decay_t<decltype(items)>::value_type item;
                item.kind = Choice<decltype(item.kind)>(Field(value, "kind"), key, names);
                item.cell = Cell(Field(value, "cell"), key, grid);
                if (!SupportsDecoration(grid.At(item.cell).kind)) Invalid(key, "requires a solid surface");
                item.yawDegrees = Scalar(Field(value, "yawDegrees"), key, -3600, 3600);
                item.scale = Scalar(Field(value, "scale"), key, 0.25, 2.5);
                if (const auto* reflected = OptionalField(value, "mirrored")) {
                    item.mirrored = As<bool>(*reflected, "mirrored");
                }
                if constexpr (std::is_same_v<decltype(item), ScenePropSpec>) {
                    item.color = Color(Field(value, "color"));
                }
                const auto duplicate = std::find_if(items.begin(), items.end(), [&](const auto& other) {
                    return other.cell == item.cell;
                });
                if (duplicate != items.end()) Invalid(key, "duplicate cell");
                items.push_back(item);
            }
        }
    };
    loadDecorations("sceneProps", cfg.sceneProps, kScenePropKeys);
    loadDecorations("surfaceDecals", cfg.surfaceDecals, kSurfaceDecalKeys);
    if (const auto* templatesField = OptionalField(root, "enemyTemplates")) {
        for (const auto& tplJson : As<Json::Array>(*templatesField, "enemyTemplates")) {
            EnemyTemplate tpl;
            tpl.name = As<std::string>(Field(tplJson, "name"), "enemyTemplates.name");
            if (tpl.name.empty()) Invalid("enemyTemplates.name", "must not be empty");
            tpl.visualVariant = Choice<EnemyVisualVariant>(
                Field(tplJson, "visualVariant"), "enemyTemplates.visualVariant", visualVariants);
            tpl.colorTint = Color(Field(tplJson, "colorTint"));
            tpl.scale = Scalar(Field(tplJson, "scale"), "enemyTemplates.scale", 0.5, 2.0);
            tpl.maxHp = Integer(Field(tplJson, "maxHp"), "enemyTemplates.maxHp", 1, 10000);
            tpl.moveSpeed = Scalar(Field(tplJson, "moveSpeed"), "enemyTemplates.moveSpeed", 0.25, 8.0);
            tpl.attackDamage = Integer(Field(tplJson, "attackDamage"), "enemyTemplates.attackDamage", 1, 999);
            tpl.baseWeight = Integer(Field(tplJson, "baseWeight"), "enemyTemplates.baseWeight", 0, 5);
            tpl.pitImmune = As<bool>(Field(tplJson, "pitImmune"), "enemyTemplates.pitImmune");
            tpl.isFlying = As<bool>(Field(tplJson, "isFlying"), "enemyTemplates.isFlying");
            tpl.goalDamage = Integer(Field(tplJson, "goalDamage"), "enemyTemplates.goalDamage", 1, 99);
            // Optional display metadata: legacy templates without these keys fall
            // back to Auto/Normal/no tags, preserving the old look and behaviour.
            if (const auto* iconField = OptionalField(tplJson, "iconKind")) {
                tpl.iconKind = Choice<EnemyIconKind>(*iconField, "enemyTemplates.iconKind", iconKinds);
            }
            if (const auto* tierField = OptionalField(tplJson, "tier")) {
                tpl.tier = Choice<EnemyTier>(*tierField, "enemyTemplates.tier", enemyTiers);
            }
            if (const auto* tagsField = OptionalField(tplJson, "tags")) {
                const auto& tags = As<Json::Array>(*tagsField, "enemyTemplates.tags");
                if (tags.size() > 8) Invalid("enemyTemplates.tags", "at most eight tags are supported");
                for (const auto& tagJson : tags) {
                    const auto& tag = As<std::string>(tagJson, "enemyTemplates.tags");
                    if (tag.empty() || tag.size() > 32) Invalid("enemyTemplates.tags", "tag length must be 1..32");
                    tpl.tags.push_back(tag);
                }
            }
            // Batch 1 combat skeleton: every field below is optional so levels
            // authored before it existed keep their exact behaviour.
            if (const auto* f = OptionalField(tplJson, "defense")) {
                tpl.defense = Integer(*f, "enemyTemplates.defense", 0, 9999);
            }
            if (const auto* f = OptionalField(tplJson, "artsResist")) {
                tpl.artsResist = Integer(*f, "enemyTemplates.artsResist", 0, 95);
            }
            if (const auto* f = OptionalField(tplJson, "hitCountHp")) {
                tpl.hitCountHp = Integer(*f, "enemyTemplates.hitCountHp", 0, 999);
            }
            if (const auto* f = OptionalField(tplJson, "attackRange")) {
                tpl.attackRange = Scalar(*f, "enemyTemplates.attackRange", 0.0, 20.0);
            }
            if (const auto* f = OptionalField(tplJson, "attackInterval")) {
                tpl.attackInterval = Scalar(*f, "enemyTemplates.attackInterval", 0.1, 30.0);
            }
            if (const auto* f = OptionalField(tplJson, "flightHeight")) {
                tpl.flightHeight = Scalar(*f, "enemyTemplates.flightHeight", 0.0, 20.0);
            }
            if (const auto* f = OptionalField(tplJson, "deathrattle")) {
                tpl.deathrattle = Choice<DeathrattleKind>(*f, "enemyTemplates.deathrattle", deathrattleKinds);
            }
            if (const auto* f = OptionalField(tplJson, "splitCount")) {
                tpl.splitCount = Integer(*f, "enemyTemplates.splitCount", 0, 16);
            }
            if (const auto* f = OptionalField(tplJson, "splitTemplateIndex")) {
                tpl.splitTemplateIndex = Integer(*f, "enemyTemplates.splitTemplateIndex", -1, 127);
            }
            if (const auto* f = OptionalField(tplJson, "explodeRadius")) {
                tpl.explodeRadius = Scalar(*f, "enemyTemplates.explodeRadius", 0.1, 10.0);
            }
            if (const auto* f = OptionalField(tplJson, "explodeDamage")) {
                tpl.explodeDamage = Integer(*f, "enemyTemplates.explodeDamage", 0, 9999);
            }
            if (const auto* f = OptionalField(tplJson, "burnDps")) {
                tpl.burnDps = Scalar(*f, "enemyTemplates.burnDps", 0.0, 999.0);
            }
            if (const auto* f = OptionalField(tplJson, "burnDuration")) {
                tpl.burnDuration = Scalar(*f, "enemyTemplates.burnDuration", 0.0, 60.0);
            }
            if (const auto* f = OptionalField(tplJson, "selfBleedPctPerSec")) {
                tpl.selfBleedPctPerSec = Scalar(*f, "enemyTemplates.selfBleedPctPerSec", 0.0, 1.0);
            }
            // Batch 2: special combat rules.
            if (const auto* f = OptionalField(tplJson, "intrinsicStealth")) {
                tpl.intrinsicStealth = As<bool>(*f, "enemyTemplates.intrinsicStealth");
            }
            if (const auto* f = OptionalField(tplJson, "openingStrikeMultiplier")) {
                tpl.openingStrikeMultiplier =
                    Scalar(*f, "enemyTemplates.openingStrikeMultiplier", 1.0, 10.0);
            }
            if (const auto* f = OptionalField(tplJson, "executeChargeSeconds")) {
                tpl.executeChargeSeconds = Scalar(*f, "enemyTemplates.executeChargeSeconds", 0.0, 30.0);
            }
            if (const auto* f = OptionalField(tplJson, "executeDamage")) {
                tpl.executeDamage = Integer(*f, "enemyTemplates.executeDamage", 0, 9999);
            }
            if (const auto* f = OptionalField(tplJson, "executeCooldown")) {
                tpl.executeCooldown = Scalar(*f, "enemyTemplates.executeCooldown", 0.5, 60.0);
            }
            if (const auto* f = OptionalField(tplJson, "refractionResistBonus")) {
                tpl.refractionResistBonus = Integer(*f, "enemyTemplates.refractionResistBonus", 0, 95);
            }
            if (const auto* f = OptionalField(tplJson, "overloadWarmupSeconds")) {
                tpl.overloadWarmupSeconds = Scalar(*f, "enemyTemplates.overloadWarmupSeconds", 0.0, 10.0);
            }
            if (const auto* f = OptionalField(tplJson, "overloadSpeedMult")) {
                tpl.overloadSpeedMult = Scalar(*f, "enemyTemplates.overloadSpeedMult", 1.0, 5.0);
            }
            if (const auto* f = OptionalField(tplJson, "overloadAttackSpeedMult")) {
                tpl.overloadAttackSpeedMult =
                    Scalar(*f, "enemyTemplates.overloadAttackSpeedMult", 1.0, 5.0);
            }
            if (const auto* f = OptionalField(tplJson, "totemAura")) {
                tpl.totemAura = Choice<TotemAuraKind>(*f, "enemyTemplates.totemAura", totemAuraKinds);
            }
            if (const auto* f = OptionalField(tplJson, "auraRadius")) {
                tpl.auraRadius = Scalar(*f, "enemyTemplates.auraRadius", 0.0, 32.0);
            }
            if (const auto* f = OptionalField(tplJson, "auraHasteBonus")) {
                tpl.auraHasteBonus = Scalar(*f, "enemyTemplates.auraHasteBonus", 0.0, 3.0);
            }
            if (const auto* f = OptionalField(tplJson, "deflectDistance")) {
                tpl.deflectDistance = Scalar(*f, "enemyTemplates.deflectDistance", 0.5, 20.0);
            }
            if (const auto* f = OptionalField(tplJson, "deflectReduction")) {
                tpl.deflectReduction = Scalar(*f, "enemyTemplates.deflectReduction", 0.0, 0.95);
            }
            // Batch 3: spatial linkage.
            if (const auto* f = OptionalField(tplJson, "unblockable")) {
                tpl.unblockable = As<bool>(*f, "enemyTemplates.unblockable");
            }
            if (const auto* f = OptionalField(tplJson, "transportable")) {
                tpl.transportable = As<bool>(*f, "enemyTemplates.transportable");
            }
            if (const auto* f = OptionalField(tplJson, "canBreachObstacles")) {
                tpl.canBreachObstacles = As<bool>(*f, "enemyTemplates.canBreachObstacles");
            }
            if (const auto* f = OptionalField(tplJson, "meleeSplashOrthogonal")) {
                tpl.meleeSplashOrthogonal = As<bool>(*f, "enemyTemplates.meleeSplashOrthogonal");
            }
            if (const auto* f = OptionalField(tplJson, "meleeSplashMaxDeltaY")) {
                tpl.meleeSplashMaxDeltaY =
                    Scalar(*f, "enemyTemplates.meleeSplashMaxDeltaY", 0.1, 10.0);
            }
            if (const auto* f = OptionalField(tplJson, "carrierCapacity")) {
                tpl.carrierCapacity = Integer(*f, "enemyTemplates.carrierCapacity", 0, 4);
            }
            if (const auto* f = OptionalField(tplJson, "carrierPickupRadius")) {
                tpl.carrierPickupRadius =
                    Scalar(*f, "enemyTemplates.carrierPickupRadius", 0.2, 3.0);
            }
            // Identity constrains the stored snapshot. Never reload panel values from the catalog.
            if (const auto* f = OptionalField(tplJson, "archetypeId"))
                tpl.archetypeId = CatalogId<EnemyArchetypeId>(*f, "enemyTemplates.archetypeId", ArchetypeKey);
            if (const auto* f = OptionalField(tplJson, "baseTemplateId"))
                tpl.baseTemplateId = CatalogId<EnemyTemplateId>(*f, "enemyTemplates.baseTemplateId",
                    [](EnemyTemplateId id) { return DescribeEnemyTemplate(id).jsonKey; });
            cfg.enemyTemplates.push_back(std::move(tpl));
        }
    }
    if (const auto* eventsField = OptionalField(root, "spawnEvents")) {
        for (const auto& evJson : As<Json::Array>(*eventsField, "spawnEvents")) {
            SpawnEvent ev;
            ev.spawnTime = Scalar(Field(evJson, "spawnTime"), "spawnEvents.spawnTime", 0.0, 3600.0);
            ev.count = Integer(Field(evJson, "count"), "spawnEvents.count", 1, 200);
            ev.interval = Scalar(Field(evJson, "interval"), "spawnEvents.interval", 0.05, 120.0);
            ev.spawnType = Choice<SpawnSourceType>(Field(evJson, "spawnType"), "spawnEvents.spawnType", spawnTypes);
            ev.spawnIndex = Integer(Field(evJson, "spawnIndex"), "spawnEvents.spawnIndex", 0, 127);
            if (const auto* dropField = OptionalField(evJson, "dropCell")) {
                ev.dropCell = Cell(*dropField, "spawnEvents.dropCell", grid);
            } else if (ev.spawnType == SpawnSourceType::Airdrop) {
                ev.dropCell = grid.Contains(cfg.entryCell) ? cfg.entryCell : TileCoord{0, 0};
            }
            if (ev.spawnType == SpawnSourceType::Airdrop && !CanAirdrop(grid.At(ev.dropCell).kind)) {
                Invalid("spawnEvents.dropCell", "airdrop landing requires walkable ground");
            }
            ev.templateIndex = Integer(Field(evJson, "templateIndex"), "spawnEvents.templateIndex", 0, 127);
            ev.pathMode = Choice<SpawnPathMode>(Field(evJson, "pathMode"), "spawnEvents.pathMode", pathModes);
            ev.targetGoalIndex = Integer(Field(evJson, "targetGoalIndex"), "spawnEvents.targetGoalIndex", -1, 127);
            if (const auto* wps = OptionalField(evJson, "waypoints")) {
                for (const auto& wpJson : As<Json::Array>(*wps, "spawnEvents.waypoints")) {
                    PathWaypoint wp;
                    wp.cell = Cell(Field(wpJson, "cell"), "waypoints.cell", grid);
                    if (grid.At(wp.cell).kind == TileKind::NoDeployHighGround) {
                        Invalid("waypoints.cell", "waypoints cannot use no-deploy high ground");
                    }
                    wp.waitSeconds = Scalar(Field(wpJson, "waitSeconds"), "waypoints.waitSeconds", 0.0, 60.0);
                    ev.waypoints.push_back(wp);
                }
            }
            cfg.spawnEvents.push_back(std::move(ev));
        }
    }
    // Modern structured waves. When present they take precedence over the flat
    // spawnEvents timeline; an empty array is treated as "not authored" so a
    // cleared editor draft can still round-trip through the legacy form.
    if (const auto* wavesField = OptionalField(root, "waves")) {
        const auto& waveValues = As<Json::Array>(*wavesField, "waves");
        if (waveValues.size() > 64) Invalid("waves", "at most 64 waves are supported");
        for (const auto& waveJson : waveValues) {
            Wave wave;
            wave.name = "第 " + std::to_string(cfg.waves.size() + 1) + " 波";
            if (const auto* nameField = OptionalField(waveJson, "name")) {
                wave.name = As<std::string>(*nameField, "waves.name");
                if (wave.name.empty()) {
                    wave.name = "第 " + std::to_string(cfg.waves.size() + 1) + " 波";
                }
            }
            if (const auto* triggerField = OptionalField(waveJson, "trigger")) {
                wave.trigger.type = Choice<WaveTriggerType>(
                    Field(*triggerField, "type"), "waves.trigger.type", triggerTypes);
                if (const auto* delay = OptionalField(*triggerField, "delaySeconds")) {
                    wave.trigger.delaySeconds = Scalar(*delay, "waves.trigger.delaySeconds", 0.0, 3600.0);
                }
                if (const auto* threshold = OptionalField(*triggerField, "remainingThreshold")) {
                    wave.trigger.remainingThreshold =
                        Integer(*threshold, "waves.trigger.remainingThreshold", 0, 999);
                }
                if (const auto* maxWait = OptionalField(*triggerField, "maxWaitSeconds")) {
                    wave.trigger.maxWaitSeconds = Scalar(*maxWait, "waves.trigger.maxWaitSeconds", 0.0, 3600.0);
                }
                if (const auto* obstacle = OptionalField(*triggerField, "obstacleCell")) {
                    wave.trigger.obstacleCell = Cell(*obstacle, "waves.trigger.obstacleCell", grid);
                }
            }
            const auto* groupsField = OptionalField(waveJson, "groups");
            if (!groupsField) Invalid("waves.groups", "missing field");
            const auto& groupValues = As<Json::Array>(*groupsField, "waves.groups");
            if (groupValues.size() > 128) Invalid("waves.groups", "at most 128 groups per wave");
            for (const auto& groupJson : groupValues) {
                WaveSpawnGroup group;
                group.offsetSeconds = Scalar(Field(groupJson, "offsetSeconds"), "waves.groups.offsetSeconds",
                                             0.0, 3600.0);
                group.count = Integer(Field(groupJson, "count"), "waves.groups.count", 1, 200);
                group.intervalSeconds = Scalar(Field(groupJson, "intervalSeconds"),
                                               "waves.groups.intervalSeconds", 0.05, 120.0);
                group.enemyTemplateId = Integer(Field(groupJson, "enemyTemplateId"),
                                                "waves.groups.enemyTemplateId", 0, 127);
                group.spawnType = Choice<SpawnSourceType>(Field(groupJson, "spawnType"),
                                                         "waves.groups.spawnType", spawnTypes);
                group.spawnIndex = 0;
                if (const auto* spawnIndex = OptionalField(groupJson, "spawnIndex")) {
                    group.spawnIndex = Integer(*spawnIndex, "waves.groups.spawnIndex", 0, 127);
                }
                if (const auto* dropField = OptionalField(groupJson, "dropCell")) {
                    group.dropCell = Cell(*dropField, "waves.groups.dropCell", grid);
                } else if (group.spawnType == SpawnSourceType::Airdrop) {
                    group.dropCell = grid.Contains(cfg.entryCell) ? cfg.entryCell : TileCoord{0, 0};
                }
                if (group.spawnType == SpawnSourceType::Airdrop && !CanAirdrop(grid.At(group.dropCell).kind)) {
                    Invalid("waves.groups.dropCell", "airdrop landing requires walkable ground");
                }
                if (const auto* pathMode = OptionalField(groupJson, "pathMode")) {
                    group.pathMode = Choice<SpawnPathMode>(*pathMode, "waves.groups.pathMode", pathModes);
                }
                if (const auto* goal = OptionalField(groupJson, "targetGoalIndex")) {
                    group.targetGoalIndex = Integer(*goal, "waves.groups.targetGoalIndex", -1, 127);
                }
                if (const auto* key = OptionalField(groupJson, "isKeyTarget")) {
                    group.isKeyTarget = As<bool>(*key, "waves.groups.isKeyTarget");
                }
                if (const auto* f = OptionalField(groupJson, "moveActivationTime")) {
                    group.moveActivationTime = Scalar(*f, "waves.groups.moveActivationTime", -1.0, 3600.0);
                }
                if (const auto* f = OptionalField(groupJson, "attackActivationTime")) {
                    group.attackActivationTime = Scalar(*f, "waves.groups.attackActivationTime", -1.0, 3600.0);
                }
                if (const auto* f = OptionalField(groupJson, "abilityActivationTime")) {
                    group.abilityActivationTime = Scalar(*f, "waves.groups.abilityActivationTime", -1.0, 3600.0);
                }
                if (const auto* f = OptionalField(groupJson, "unloadCell")) {
                    group.unloadCell = Cell(*f, "waves.groups.unloadCell", grid);
                }
                if (const auto* wps = OptionalField(groupJson, "waypoints")) {
                    for (const auto& wpJson : As<Json::Array>(*wps, "waves.groups.waypoints")) {
                        PathWaypoint wp;
                        wp.cell = Cell(Field(wpJson, "cell"), "waypoints.cell", grid);
                        if (grid.At(wp.cell).kind == TileKind::NoDeployHighGround) {
                            Invalid("waypoints.cell", "waypoints cannot use no-deploy high ground");
                        }
                        wp.waitSeconds = Scalar(Field(wpJson, "waitSeconds"), "waypoints.waitSeconds", 0.0, 60.0);
                        group.waypoints.push_back(wp);
                    }
                }
                wave.groups.push_back(std::move(group));
            }
            cfg.waves.push_back(std::move(wave));
        }
    }
    if (!cfg.waves.empty()) {
        // Structured waves are the single source of truth for this level.
        cfg.spawnEvents.clear();
    } else if (!cfg.spawnEvents.empty()) {
        // Legacy flat timeline: auto-expand it into the equivalent single wave so
        // every runtime/editor consumer works on the structured representation.
        // spawnEvents stays populated so the original JSON keeps round-tripping
        // byte-for-byte until the editor explicitly edits the wave track.
        cfg.waves = BuildEffectiveWaves(cfg);
        cfg.originalSpawnEvents = std::make_shared<const std::vector<SpawnEvent>>(cfg.spawnEvents);
    }
    const auto& atmosphere = Field(root, "defaultAtmosphere");
    cfg.defaultAtmosphere = {
        Scalar(Field(atmosphere, "sunElevation"), "sunElevation", -5, 90),
        Scalar(Field(atmosphere, "sunAzimuth"), "sunAzimuth", 0, 360),
        Choice<EnvironmentState>(Field(atmosphere, "environment"), "environment", environments),
        As<bool>(Field(atmosphere, "springsEnabled"), "springsEnabled"),
        As<bool>(Field(atmosphere, "overrideFogDensity"), "overrideFogDensity"),
        Scalar(Field(atmosphere, "fogDensity"), "fogDensity", 0, 5)};
    if (const auto* preset = OptionalField(atmosphere, "preset")) {
        cfg.defaultAtmosphere.preset = Choice<AtmospherePreset>(*preset, "preset", kAtmospherePresetKeys);
    }
    if (const auto* tide = OptionalField(atmosphere, "tideLevel")) {
        cfg.defaultAtmosphere.tideLevel = Scalar(*tide, "tideLevel", -0.18F, 0.80F);
    }
    if (enforcePlayable) {
        const RouteField multiRoutes(grid, cfg.goals, {}, std::nullopt, cfg.portals);
        for (const auto spawn : cfg.groundSpawns) {
            if (!multiRoutes.ReachesGoal(spawn)) {
                Invalid("tiles", "every ground spawn must reach at least one goal");
            }
        }
    }
    if (OptionalField(root, "enemyTemplates") && cfg.enemyTemplates.empty() &&
        (!cfg.spawnEvents.empty() || std::any_of(cfg.waves.begin(), cfg.waves.end(),
            [](const Wave& wave) { return !wave.groups.empty(); })))
        Invalid("enemyTemplates", "empty table cannot satisfy spawn references");
    cfg.ValidateEnemyTemplates();
    cfg.ValidateObstacles(grid);
    return level;
}


std::string CustomLevelKey(std::string_view name) {
    std::string key(name);
    for (char& ch : key) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + ('a' - 'A'));
    }
    if (key.size() >= 5 && key.compare(key.size() - 5, 5, ".json") == 0) key.resize(key.size() - 5);
    if (key.empty() || key.size() > 48 || key.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_") != std::string::npos) {
        Invalid("filename", "use 1 to 48 letters, digits, hyphens or underscores");
    }
    constexpr std::string_view reserved[]{"classic", "fungi_dam", "con", "prn", "aux", "nul"};
    const bool device = key.size() == 4 && key[3] >= '0' && key[3] <= '9' &&
                        (key.compare(0, 3, "com") == 0 || key.compare(0, 3, "lpt") == 0);
    if (device || std::find(std::begin(reserved), std::end(reserved), key) != std::end(reserved)) {
        Invalid("filename", "reserved level or device name");
    }
    return key;
}

namespace {

void WriteString(std::ostream& os, std::string_view value) {
    os << '"';
    constexpr char hex[] = "0123456789abcdef";
    for (const char ch : value) {
        const auto c = static_cast<unsigned char>(ch);
        if (c == '"' || c == '\\') os << '\\' << ch;
        else if (c < 0x20) os << "\\u00" << hex[c >> 4] << hex[c & 15];
        else os << ch;
    }
    os << '"';
}

void WriteCell(std::ostream& os, TileCoord value) {
    os << '[' << value.x << ", " << value.z << ']';
}

void WriteColor(std::ostream& os, glm::vec3 value) {
    os << '[' << value.x << ", " << value.y << ", " << value.z << ']';
}

template <typename Range, typename Write>
void WriteList(std::ostream& os, const Range& values, Write write) {
    os << '[';
    const char* separator = "\n";
    for (const auto& value : values) {
        os << separator << "    ";
        write(value);
        separator = ",\n";
    }
    if (std::begin(values) != std::end(values)) os << "\n  ";
    os << ']';
}

} // namespace

std::string SerializeLevelJson(const LevelData& level) {
    const auto& cfg = level.config;
    const auto& grid = level.grid;
    constexpr const char* kinds[]{"ground", "build", "path", "start", "goal", "obstacle", "pit",
                                  "void", "fence", "no_deploy_ground", "no_deploy_high"};
    constexpr const char* effects[]{"none", "originium", "heal", "haste"};
    constexpr const char* facings[]{"north", "east", "south", "west"};
    constexpr const char* fungi[]{"jelly", "stained_glass", "cluster"};
    constexpr const char* envs[]{"normal", "tide", "darkness", "freeze", "originium_storm"};
    constexpr const char* visuals[]{"red_monster", "fur_monster", "pink_sheep", "lamb"};
    constexpr const char* spawnTypes[]{"ground", "air", "airdrop"};
    constexpr const char* pathModes[]{"flow_field", "waypoints"};
    constexpr const char* triggerTypes[]{"after_time", "previous_wave_cleared", "remaining_at_most",
                                         "target_defeated", "obstacle_destroyed"};
    constexpr const char* deathrattleKeys[]{"none", "split", "explode"};
    constexpr const char* totemAuraKeys[]{"none", "haste", "stealth", "deflect"};
    const auto effectiveGround = cfg.EffectiveGroundSpawns();
    const auto effectiveGoals = cfg.EffectiveGoals();
    const TileCoord entryCell = !effectiveGround.empty() ? effectiveGround.front()
        : (!cfg.airSpawns.empty() ? cfg.airSpawns.front() : kInvalidCell);
    const TileCoord goalCell = !effectiveGoals.empty() ? effectiveGoals.front() : kInvalidCell;
    std::ostringstream os;
    os.imbue(std::locale::classic());
    os << std::boolalpha << std::setprecision(std::numeric_limits<float>::max_digits10);
    os << "{\n  \"id\": ";
    if (cfg.id == LevelId::Custom || cfg.id == LevelId::Builtin) WriteString(os, cfg.customId);
    else WriteString(os, cfg.id == LevelId::Classic ? "classic" : "fungi_dam");
    os << ",\n  \"name\": ";
    WriteString(os, cfg.name);
    os << ",\n  \"displayName\": ";
    WriteString(os, cfg.EffectiveDisplayName());
    os << ",\n  \"initialCost\": " << std::clamp(cfg.initialCost, 0, 99)
       << ",\n  \"initialBaseHp\": " << std::clamp(cfg.initialBaseHp, 1, 999);
    os << ",\n  \"cols\": " << grid.CellsX() << ",\n  \"rows\": " << grid.CellsZ();
    if (grid.Contains(entryCell)) {
        os << ",\n  \"entryCell\": ";
        WriteCell(os, entryCell);
    }
    if (grid.Contains(goalCell)) {
        os << ",\n  \"goalCell\": ";
        WriteCell(os, goalCell);
    }
    const auto cells = [&](const auto& values) { WriteList(os, values, [&](TileCoord c) { WriteCell(os, c); }); };
    os << ",\n  \"groundSpawns\": ";
    cells(effectiveGround);
    os << ",\n  \"airSpawns\": ";
    cells(cfg.airSpawns);
    os << ",\n  \"goals\": ";
    cells(effectiveGoals);
    os << ",\n  \"tiles\": [\n";
    for (int z = 0; z < grid.CellsZ(); ++z) {
        if (z) os << ",\n";
        os << "    [\n";
        for (int x = 0; x < grid.CellsX(); ++x) {
            if (x) os << ",\n";
            const auto& t = grid.At({x, z});
            os << "      {\"kind\": \"" << kinds[static_cast<int>(t.kind)] << "\", \"height\": " << t.height
               << ", \"effect\": \"" << effects[static_cast<int>(t.effect)] << "\", \"boxAllowed\": " << t.boxAllowed << '}';
        }
        os << "\n    ]";
    }
    os << "\n  ],\n  \"portals\": ";
    WriteList(os, cfg.portals, [&](const PortalPair& p) {
        os << "{\"id\": " << p.id << ", \"entryCell\": ";
        WriteCell(os, p.entryCell);
        os << ", \"exitCell\": ";
        WriteCell(os, p.exitCell);
        os << ", \"entryFacing\": \"" << facings[static_cast<int>(p.entryFacing)]
           << "\", \"exitFacing\": \"" << facings[static_cast<int>(p.exitFacing)] << "\", \"color\": ";
        WriteColor(os, p.color);
        os << '}';
    });
    std::vector<TileCoord> springs;
    for (const auto cell : cfg.springCells) if (grid.Contains(cell)) springs.push_back(cell);
    os << ",\n  \"springs\": ";
    cells(springs);
    os << ",\n  \"pillars\": ";
    cells(cfg.pillarCells);
    if (!cfg.breachableRocks.empty()) {
        os << ",\n  \"breachableRocks\": [";
        bool first = true;
        for (const auto& rock : cfg.breachableRocks) {
            if (!first) os << ", ";
            first = false;
            os << "{\"cell\": ";
            WriteCell(os, rock.cell);
            os << ", \"maxHp\": " << rock.maxHp << '}';
        }
        os << ']';
    }
    bool anyPillarYaw = false;
    for (std::size_t i = 0; i < cfg.pillarCells.size(); ++i) {
        if (std::abs(cfg.PillarYawAt(i)) > 1e-3F) {
            anyPillarYaw = true;
            break;
        }
    }
    if (anyPillarYaw) {
        os << ",\n  \"pillarYawDegrees\": [";
        for (std::size_t i = 0; i < cfg.pillarCells.size(); ++i) {
            if (i) os << ", ";
            os << cfg.PillarYawAt(i);
        }
        os << ']';
    }
    os << ",\n  \"resonanceSeeds\": ";
    cells(cfg.resonanceSeeds);
    os << ",\n  \"fungiProps\": ";
    WriteList(os, cfg.fungiProps, [&](const FungiPropSpec& f) {
        os << "{\"kind\": \"" << fungi[static_cast<int>(f.kind)] << "\", \"cell\": ";
        WriteCell(os, f.cell);
        os << ", \"offsetXZ\": [" << f.offsetXZ.x << ", " << f.offsetXZ.y << "], \"scale\": " << f.scale
           << ", \"yawRad\": " << f.yawRad << ", \"yawDegrees\": " << f.YawDegrees() << ", \"color\": ";
        WriteColor(os, f.color);
        os << ", \"emitPointLight\": " << f.emitPointLight << '}';
    });
    const auto writeDecorations = [&](const char* key, const auto& items, const auto& names) {
        if (items.empty()) return;
        os << ",\n  \"" << key << "\": ";
        WriteList(os, items, [&](const auto& item) {
            os << "{\"kind\": \"" << names[static_cast<int>(item.kind)] << "\", \"cell\": ";
            WriteCell(os, item.cell);
            os << ", \"yawDegrees\": " << item.yawDegrees << ", \"scale\": " << item.scale;
            if constexpr (std::is_same_v<std::decay_t<decltype(item)>, ScenePropSpec>) {
                os << ", \"color\": ";
                WriteColor(os, item.color);
            }
            if (item.mirrored) os << ", \"mirrored\": true";
            os << '}';
        });
    };
    writeDecorations("sceneProps", cfg.sceneProps, kScenePropKeys);
    writeDecorations("surfaceDecals", cfg.surfaceDecals, kSurfaceDecalKeys);
    if (!cfg.enemyTemplates.empty()) {
        const EnemyTemplate defaults;
        os << ",\n  \"enemyTemplates\": ";
        WriteList(os, cfg.enemyTemplates, [&](const EnemyTemplate& t) {
            os << "{\"name\": ";
            WriteString(os, t.name);
            if (t.archetypeId) {
                os << ", \"archetypeId\": ";
                WriteString(os, ArchetypeKey(*t.archetypeId));
            }
            if (t.baseTemplateId) {
                os << ", \"baseTemplateId\": ";
                WriteString(os, DescribeEnemyTemplate(*t.baseTemplateId).jsonKey);
            }
            os << ", \"visualVariant\": \"" << visuals[static_cast<int>(t.visualVariant)]
               << "\", \"colorTint\": ";
            WriteColor(os, t.colorTint);
            os << ", \"scale\": " << t.scale
               << ", \"maxHp\": " << t.maxHp
               << ", \"moveSpeed\": " << t.moveSpeed
               << ", \"attackDamage\": " << t.attackDamage
               << ", \"baseWeight\": " << t.baseWeight
               << ", \"pitImmune\": " << t.pitImmune
               << ", \"isFlying\": " << t.isFlying
               << ", \"goalDamage\": " << t.goalDamage;
            if (t.iconKind != EnemyIconKind::Auto) {
                os << ", \"iconKind\": \"" << EnemyIconKindKey(t.iconKind) << '"';
            }
            if (t.tier != EnemyTier::Normal) {
                os << ", \"tier\": \"" << EnemyTierKey(t.tier) << '"';
            }
            if (!t.tags.empty()) {
                os << ", \"tags\": [";
                for (std::size_t ti = 0; ti < t.tags.size(); ++ti) {
                    if (ti) os << ", ";
                    WriteString(os, t.tags[ti]);
                }
                os << ']';
            }
            // Batch 1 combat skeleton: write a field only when it deviates from the
            // default so pre-existing levels serialize byte-identically.
            if (t.defense != defaults.defense) os << ", \"defense\": " << t.defense;
            if (t.artsResist != defaults.artsResist) os << ", \"artsResist\": " << t.artsResist;
            if (t.hitCountHp != defaults.hitCountHp) os << ", \"hitCountHp\": " << t.hitCountHp;
            if (t.attackRange != defaults.attackRange) os << ", \"attackRange\": " << t.attackRange;
            if (t.attackInterval != defaults.attackInterval) {
                os << ", \"attackInterval\": " << t.attackInterval;
            }
            if (t.flightHeight != defaults.flightHeight) os << ", \"flightHeight\": " << t.flightHeight;
            if (t.deathrattle != defaults.deathrattle) {
                os << ", \"deathrattle\": \""
                   << deathrattleKeys[std::clamp(static_cast<int>(t.deathrattle), 0,
                                                 static_cast<int>(DeathrattleKind::Explode))]
                   << '"';
            }
            if (t.splitCount != defaults.splitCount) os << ", \"splitCount\": " << t.splitCount;
            if (t.splitTemplateIndex != defaults.splitTemplateIndex) {
                os << ", \"splitTemplateIndex\": " << t.splitTemplateIndex;
            }
            if (t.explodeRadius != defaults.explodeRadius) {
                os << ", \"explodeRadius\": " << t.explodeRadius;
            }
            if (t.explodeDamage != defaults.explodeDamage) {
                os << ", \"explodeDamage\": " << t.explodeDamage;
            }
            if (t.burnDps != defaults.burnDps) os << ", \"burnDps\": " << t.burnDps;
            if (t.burnDuration != defaults.burnDuration) {
                os << ", \"burnDuration\": " << t.burnDuration;
            }
            if (t.selfBleedPctPerSec != defaults.selfBleedPctPerSec) {
                os << ", \"selfBleedPctPerSec\": " << t.selfBleedPctPerSec;
            }
            // Batch 2 special combat rules, written only when they deviate.
            if (t.intrinsicStealth) os << ", \"intrinsicStealth\": true";
            if (t.openingStrikeMultiplier != defaults.openingStrikeMultiplier) {
                os << ", \"openingStrikeMultiplier\": " << t.openingStrikeMultiplier;
            }
            if (t.executeChargeSeconds != defaults.executeChargeSeconds) {
                os << ", \"executeChargeSeconds\": " << t.executeChargeSeconds;
            }
            if (t.executeDamage != defaults.executeDamage) {
                os << ", \"executeDamage\": " << t.executeDamage;
            }
            if (t.executeCooldown != defaults.executeCooldown) {
                os << ", \"executeCooldown\": " << t.executeCooldown;
            }
            if (t.refractionResistBonus != defaults.refractionResistBonus) {
                os << ", \"refractionResistBonus\": " << t.refractionResistBonus;
            }
            if (t.overloadWarmupSeconds != defaults.overloadWarmupSeconds) {
                os << ", \"overloadWarmupSeconds\": " << t.overloadWarmupSeconds;
            }
            if (t.overloadSpeedMult != defaults.overloadSpeedMult) {
                os << ", \"overloadSpeedMult\": " << t.overloadSpeedMult;
            }
            if (t.overloadAttackSpeedMult != defaults.overloadAttackSpeedMult) {
                os << ", \"overloadAttackSpeedMult\": " << t.overloadAttackSpeedMult;
            }
            if (t.totemAura != defaults.totemAura) {
                os << ", \"totemAura\": \""
                   << totemAuraKeys[std::clamp(static_cast<int>(t.totemAura), 0,
                                               static_cast<int>(TotemAuraKind::Deflect))]
                   << '"';
            }
            if (t.auraRadius != defaults.auraRadius) os << ", \"auraRadius\": " << t.auraRadius;
            if (t.auraHasteBonus != defaults.auraHasteBonus) {
                os << ", \"auraHasteBonus\": " << t.auraHasteBonus;
            }
            if (t.deflectDistance != defaults.deflectDistance) {
                os << ", \"deflectDistance\": " << t.deflectDistance;
            }
            if (t.deflectReduction != defaults.deflectReduction) {
                os << ", \"deflectReduction\": " << t.deflectReduction;
            }
            // Batch 3 spatial linkage, written only when it deviates.
            if (t.unblockable) os << ", \"unblockable\": true";
            if (t.transportable) os << ", \"transportable\": true";
            if (t.canBreachObstacles) os << ", \"canBreachObstacles\": true";
            if (t.meleeSplashOrthogonal) os << ", \"meleeSplashOrthogonal\": true";
            if (t.meleeSplashMaxDeltaY != defaults.meleeSplashMaxDeltaY) {
                os << ", \"meleeSplashMaxDeltaY\": " << t.meleeSplashMaxDeltaY;
            }
            if (t.carrierCapacity != defaults.carrierCapacity) {
                os << ", \"carrierCapacity\": " << t.carrierCapacity;
            }
            if (t.carrierPickupRadius != defaults.carrierPickupRadius) {
                os << ", \"carrierPickupRadius\": " << t.carrierPickupRadius;
            }
            os << '}';
        });
    }
    const bool flatTimeline = cfg.UseFlatTimeline();
    if (!cfg.waves.empty() && !flatTimeline) {
        os << ",\n  \"waves\": ";
        WriteList(os, cfg.waves, [&](const Wave& wave) {
            os << "{\"name\": ";
            WriteString(os, wave.name);
            os << ", \"trigger\": {\"type\": \""
               << triggerTypes[std::clamp(static_cast<int>(wave.trigger.type), 0,
                                          static_cast<int>(WaveTriggerType::Count) - 1)]
               << "\", \"delaySeconds\": " << wave.trigger.delaySeconds
               << ", \"remainingThreshold\": " << wave.trigger.remainingThreshold
               << ", \"maxWaitSeconds\": " << wave.trigger.maxWaitSeconds;
            if (wave.trigger.type == WaveTriggerType::ObstacleDestroyed &&
                grid.Contains(wave.trigger.obstacleCell)) {
                os << ", \"obstacleCell\": ";
                WriteCell(os, wave.trigger.obstacleCell);
            }
            os << "}, \"groups\": [";
            for (std::size_t gi = 0; gi < wave.groups.size(); ++gi) {
                const auto& g = wave.groups[gi];
                if (gi) os << ", ";
                os << "{\"offsetSeconds\": " << g.offsetSeconds
                   << ", \"count\": " << g.count
                   << ", \"intervalSeconds\": " << g.intervalSeconds
                   << ", \"enemyTemplateId\": " << g.enemyTemplateId
                   << ", \"spawnType\": \"" << spawnTypes[static_cast<int>(g.spawnType)]
                   << "\", \"spawnIndex\": " << g.spawnIndex;
                if (g.spawnType == SpawnSourceType::Airdrop) {
                    os << ", \"dropCell\": ";
                    WriteCell(os, g.dropCell);
                }
                os << ", \"pathMode\": \"" << pathModes[static_cast<int>(g.pathMode)]
                   << "\", \"targetGoalIndex\": " << g.targetGoalIndex
                   << ", \"isKeyTarget\": " << g.isKeyTarget;
                // Batch 1: only write activation times that were actually authored.
                if (g.moveActivationTime != -1.0F) {
                    os << ", \"moveActivationTime\": " << g.moveActivationTime;
                }
                if (g.attackActivationTime != -1.0F) {
                    os << ", \"attackActivationTime\": " << g.attackActivationTime;
                }
                if (g.abilityActivationTime != -1.0F) {
                    os << ", \"abilityActivationTime\": " << g.abilityActivationTime;
                }
                if (grid.Contains(g.unloadCell)) {
                    os << ", \"unloadCell\": ";
                    WriteCell(os, g.unloadCell);
                }
                os << ", \"waypoints\": [";
                for (std::size_t wi = 0; wi < g.waypoints.size(); ++wi) {
                    if (wi) os << ", ";
                    os << "{\"cell\": ";
                    WriteCell(os, g.waypoints[wi].cell);
                    os << ", \"waitSeconds\": " << g.waypoints[wi].waitSeconds << '}';
                }
                os << "]}";
            }
            os << "]}";
        });
    } else if (flatTimeline) {
        os << ",\n  \"spawnEvents\": ";
        WriteList(os, cfg.spawnEvents, [&](const SpawnEvent& e) {
            os << "{\"spawnTime\": " << e.spawnTime
               << ", \"count\": " << e.count
               << ", \"interval\": " << e.interval
               << ", \"spawnType\": \"" << spawnTypes[static_cast<int>(e.spawnType)]
               << "\", \"spawnIndex\": " << e.spawnIndex;
            if (e.spawnType == SpawnSourceType::Airdrop) {
                os << ", \"dropCell\": ";
                WriteCell(os, e.dropCell);
            }
            os << ", \"templateIndex\": " << e.templateIndex
               << ", \"pathMode\": \"" << pathModes[static_cast<int>(e.pathMode)]
               << "\", \"targetGoalIndex\": " << e.targetGoalIndex
               << ", \"waypoints\": [";
            for (std::size_t wi = 0; wi < e.waypoints.size(); ++wi) {
                if (wi) os << ", ";
                os << "{\"cell\": ";
                WriteCell(os, e.waypoints[wi].cell);
                os << ", \"waitSeconds\": " << e.waypoints[wi].waitSeconds << '}';
            }
            os << "]}";
        });
    }
    const auto& a = cfg.defaultAtmosphere;
    os << ",\n  \"defaultAtmosphere\": {\n    \"sunElevation\": " << a.sunElevation
       << ",\n    \"sunAzimuth\": " << a.sunAzimuth << ",\n    \"environment\": \""
       << envs[static_cast<int>(a.environment)] << "\",\n    \"springsEnabled\": " << a.springsEnabled
       << ",\n    \"overrideFogDensity\": " << a.overrideFogDensity << ",\n    \"fogDensity\": " << a.fogDensity;
    if (a.preset != AtmospherePreset::Legacy) {
        os << ",\n    \"preset\": \"" << kAtmospherePresetKeys[static_cast<int>(a.preset)] << '"';
    }
    if (a.tideLevel) os << ",\n    \"tideLevel\": " << *a.tideLevel;
    os << "\n  }\n}\n";
    return os.str();
}

std::vector<LevelFile> DiscoverLevelFiles(const std::filesystem::path& directory) {
    std::vector<LevelFile> entries;
    const auto scan = [&](const std::filesystem::path& folder, bool readOnly) {
        std::vector<std::filesystem::path> paths;
        std::error_code error;
        for (std::filesystem::directory_iterator it(folder, error), end;
             !error && it != end; it.increment(error)) {
            const auto& path = it->path();
            std::error_code typeError;
            if (path.filename().u8string().front() != '.' && path.extension() == ".json" &&
                it->is_regular_file(typeError)) {
                paths.push_back(path);
            }
        }
        std::sort(paths.begin(), paths.end(), [](const auto& a, const auto& b) {
            return a.filename().u8string() < b.filename().u8string();
        });
        std::size_t number = 0;
        for (const auto& path : paths) {
            try {
                const auto stem = CustomLevelKey(path.stem().u8string());
                const auto source = ReadLevelJson(path);
                if (!source) continue;
                const LevelId id = readOnly ? LevelId::Builtin : LevelId::Custom;
                const auto parsed = ParseLevelJson(*source, id);
                const auto title = parsed.config.EffectiveDisplayName();
                const auto key = readOnly ? "builtin:" + stem : stem;
                if (std::any_of(entries.begin(), entries.end(),
                                [&](const LevelFile& entry) { return entry.key == key; })) continue;
                if (readOnly) ++number;
                const auto label = readOnly ? std::to_string(number) + ". " + title
                                            : title + " (" + stem + ")";
                entries.push_back({key, label, title, id, path, parsed.grid.CellsX(), parsed.grid.CellsZ(),
                                   parsed.config.TotalEnemyCount(), readOnly, readOnly ? number : 0});
            } catch (const std::bad_alloc&) {
                throw;
            } catch (const std::exception& error) {
                std::cerr << "Skipping level " << path.u8string() << ": " << error.what() << '\n';
            }
        }
    };
    scan(directory, true);
    scan(CustomLevelsDirectory(directory), false);
    return entries;
}

std::optional<std::size_t> NextBuiltinLevel(const std::vector<LevelFile>& levels, std::string_view currentKey) {
    const auto end = std::find_if(levels.begin(), levels.end(), [](const LevelFile& entry) { return !entry.readOnly; });
    if (end == levels.begin()) return std::nullopt;
    const auto current = std::find_if(levels.begin(), end,
                                      [currentKey](const LevelFile& entry) { return entry.key == currentKey; });
    if (current == end || std::next(current) == end) return 0;
    return static_cast<std::size_t>(std::next(current) - levels.begin());
}

namespace {

// Validate before any clamping or enum indexing in the writer. Keep the
// original flat spelling for persistence, validating only its effective view.
void ValidateSave(const LevelData& level) {
    const auto validate = [&](const LevelConfig& cfg) {
        cfg.ValidateEnemyTemplates();
        cfg.ValidateObstacles(level.grid);
    };
    if (level.config.originalSpawnEvents || !level.config.spawnEvents.empty()) {
        auto effective = level.config;
        effective.NormalizeTimeline();
        validate(effective);
    } else {
        validate(level.config);
    }
}

void CheckLevelBytes(std::string_view text) {
    if (text.size() > kMaxLevelJsonBytes)
        throw LevelSizeError("Level exceeds 1048576 bytes: " + std::to_string(text.size()));
}

void WriteFileAtomic(const std::filesystem::path& destination, std::string_view text) {
    CheckLevelBytes(text);
    std::filesystem::create_directories(destination.parent_path());
    auto pending = destination;
    pending += ".editor-tmp";
    std::error_code ignored;
    std::filesystem::remove(pending, ignored);
    try {
        std::ofstream out(pending, std::ios::binary);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.close();
        if (!out) throw std::runtime_error("Could not write the level file.");
        std::filesystem::rename(pending, destination);
    } catch (...) {
        std::filesystem::remove(pending, ignored);
        throw;
    }
}

} // namespace

std::string SaveCustomLevel(const std::filesystem::path& directory, const LevelData& level, std::string_view filename) {
    const auto key = CustomLevelKey(filename);
    auto saved = level;
    saved.config.id = LevelId::Custom;
    saved.config.customId = key;
    if (saved.config.displayName.empty()) saved.config.displayName = saved.config.name;
    if (saved.config.name.empty()) saved.config.name = saved.config.displayName;
    ValidateSave(saved);
    const auto text = SerializeLevelJson(saved);
    CheckLevelBytes(text);
    ParseLevelJson(text, LevelId::Custom, false);

    const auto customDir = CustomLevelsDirectory(directory);
    const auto destination = customDir / (key + ".json");
    WriteFileAtomic(destination, text);
    return key;
}

bool DeleteCustomLevel(const std::filesystem::path& directory, const std::filesystem::path& filePath) {
    const auto stem = filePath.stem().u8string();
    if (stem == "classic" || stem == "fungi_dam") return false;
    std::error_code ec;
    const auto canonicalDir = std::filesystem::weakly_canonical(directory, ec);
    const auto canonicalFile = std::filesystem::weakly_canonical(filePath, ec);
    if (ec) return false;
    // Only allow deleting files strictly under levelDir or levelDir/custom.
    const auto rel = canonicalFile.lexically_relative(canonicalDir);
    if (rel.empty() || rel.u8string().rfind("..", 0) == 0) return false;
    return std::filesystem::remove(canonicalFile, ec) && !ec;
}

std::string RenameCustomLevel(const std::filesystem::path& directory, const std::filesystem::path& oldPath,
                              const LevelData& level, std::string_view newFilename) {
    const auto newKey = SaveCustomLevel(directory, level, newFilename);
    const auto newPath = CustomLevelsDirectory(directory) / (newKey + ".json");
    std::error_code ec;
    if (!oldPath.empty() && std::filesystem::exists(oldPath, ec) &&
        std::filesystem::weakly_canonical(oldPath, ec) != std::filesystem::weakly_canonical(newPath, ec)) {
        DeleteCustomLevel(directory, oldPath);
    }
    return newKey;
}

bool HasAutosaveDraft(const std::filesystem::path& directory) {
    std::error_code ec;
    return std::filesystem::is_regular_file(AutosavePath(directory), ec);
}

void SaveAutosaveDraft(const std::filesystem::path& directory, const LevelData& level) {
    auto draft = level;
    draft.config.id = LevelId::Custom;
    if (draft.config.customId.empty() || draft.config.customId == "classic" || draft.config.customId == "fungi_dam") {
        draft.config.customId = "autosave_draft";
    }
    if (draft.config.displayName.empty()) draft.config.displayName = draft.config.name;
    if (draft.config.name.empty()) draft.config.name = "未命名草稿";
    ValidateSave(draft);
    const auto text = SerializeLevelJson(draft);
    CheckLevelBytes(text);
    ParseLevelJson(text, LevelId::Custom, false);
    WriteFileAtomic(AutosavePath(directory), text);
}

std::optional<LevelData> LoadAutosaveDraft(const std::filesystem::path& directory) {
    try {
        const auto source = ReadLevelJson(AutosavePath(directory));
        if (!source) return std::nullopt;
        return ParseLevelJson(*source, LevelId::Custom, false);
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

void ClearAutosaveDraft(const std::filesystem::path& directory) {
    std::error_code ec;
    std::filesystem::remove(AutosavePath(directory), ec);
}
