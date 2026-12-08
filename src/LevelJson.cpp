#include "LevelJson.h"

#include "RouteField.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <limits>
#include <locale>
#include <sstream>
#include <map>
#include <stdexcept>
#include <variant>

namespace {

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

glm::vec3 Color(const Json& value) {
    const auto& v = Array(value, "color", 3);
    return {Scalar(v[0], "color", 0, 1), Scalar(v[1], "color", 0, 1), Scalar(v[2], "color", 0, 1)};
}

} // namespace

std::filesystem::path LevelJsonPath(const std::filesystem::path& directory, LevelId level) {
    return directory / (level == LevelId::Classic ? "classic.json" : "fungi_dam.json");
}

std::optional<std::string> ReadLevelJson(const std::filesystem::path& file) {
    constexpr std::uintmax_t kMaxBytes = 1024 * 1024;
    std::error_code error;
    const auto size = std::filesystem::file_size(file, error);
    if (error == std::errc::no_such_file_or_directory) return std::nullopt;
    if (error || size > kMaxBytes) throw std::runtime_error("Cannot read level file: " + file.u8string());
    std::ifstream input(file, std::ios::binary);
    std::string text(static_cast<std::size_t>(size), '\0');
    if (!input.read(text.data(), static_cast<std::streamsize>(text.size())) ||
        input.peek() != std::char_traits<char>::eof() || input.bad()) {
        throw std::runtime_error("Cannot read complete level file: " + file.u8string());
    }
    return text;
}

LevelData ParseLevelJson(std::string_view text, LevelId expected) {

    constexpr std::string_view kinds[]{"ground", "build", "path", "start", "goal", "obstacle", "pit"};
    constexpr std::string_view effects[]{"none", "originium", "heal", "haste"};
    constexpr std::string_view facings[]{"north", "east", "south", "west"};
    constexpr std::string_view fungiKinds[]{"jelly", "stained_glass", "cluster"};
    constexpr std::string_view environments[]{"normal", "tide", "darkness", "freeze", "originium_storm"};
    const auto root = Parser(text).Parse();
    LevelData level{LevelConfig{}, MapGrid{16, 8, 1.0F}};
    auto& cfg = level.config;
    auto& grid = level.grid;
    const auto& id = As<std::string>(Field(root, "id"), "id");
    if (id == "classic") cfg.id = LevelId::Classic;
    else if (id == "fungi_dam") cfg.id = LevelId::FungiOldDam;
    else {
        cfg.id = LevelId::Custom;
        cfg.customId = CustomLevelKey(id);
        if (cfg.customId != id) Invalid("id", "expected a lowercase custom filename stem");
    }
    if (cfg.id != expected) Invalid("id", "does not match requested level");
    cfg.name = As<std::string>(Field(root, "name"), "name");
    if (cfg.name.empty()) Invalid("name", "must not be empty");
    Integer(Field(root, "cols"), "cols", grid.CellsX(), grid.CellsX());
    Integer(Field(root, "rows"), "rows", grid.CellsZ(), grid.CellsZ());
    cfg.entryCell = Cell(Field(root, "entryCell"), "entryCell", grid);
    cfg.goalCell = Cell(Field(root, "goalCell"), "goalCell", grid);
    const auto& rows = Array(Field(root, "tiles"), "tiles", static_cast<std::size_t>(grid.CellsZ()));
    int starts = 0;
    int goals = 0;
    for (int z = 0; z < grid.CellsZ(); ++z) {
        const auto& row = Array(rows[static_cast<std::size_t>(z)], "tile row", static_cast<std::size_t>(grid.CellsX()));
        for (int x = 0; x < grid.CellsX(); ++x) {
            const auto& tile = row[static_cast<std::size_t>(x)];
            const auto kind = Choice<TileKind>(Field(tile, "kind"), "kind", kinds);
            starts += kind == TileKind::Start;
            goals += kind == TileKind::Goal;
            grid.SetTile({x, z}, {kind, Scalar(Field(tile, "height"), "height", -16, 16),
                                 As<bool>(Field(tile, "boxAllowed"), "boxAllowed"),
                                 Choice<TileEffect>(Field(tile, "effect"), "effect", effects)});
        }
    }
    if (starts != 1 || goals != 1 || grid.At(cfg.entryCell).kind != TileKind::Start ||
        grid.At(cfg.goalCell).kind != TileKind::Goal) Invalid("tiles", "entry and goal markers must match");
    const auto loadCells = [&](std::string_view name, std::vector<TileCoord>& cells) {
        for (const auto& value : As<Json::Array>(Field(root, name), name)) {
            const auto cell = Cell(value, name, grid);
            if (std::find(cells.begin(), cells.end(), cell) != cells.end()) Invalid(name, "duplicate cell");
            cells.push_back(cell);
        }
    };
    loadCells("pillars", cfg.pillarCells);
    loadCells("resonanceSeeds", cfg.resonanceSeeds);
    const auto& springs = As<Json::Array>(Field(root, "springs"), "springs");
    if (springs.size() > cfg.springCells.size()) Invalid("springs", "at most two spring cells are supported");
    for (std::size_t i = 0; i < springs.size(); ++i) cfg.springCells[i] = Cell(springs[i], "springs", grid);
    for (const auto& portal : As<Json::Array>(Field(root, "portals"), "portals")) {
        PortalPair pair;
        pair.id = Integer(Field(portal, "id"), "portal id", 0, cfg.id == LevelId::Custom ? 1 : 127);
        pair.entryCell = Cell(Field(portal, "entryCell"), "entryCell", grid);
        pair.exitCell = Cell(Field(portal, "exitCell"), "exitCell", grid);
        pair.entryFacing = Choice<Facing>(Field(portal, "entryFacing"), "entryFacing", facings);
        pair.exitFacing = Choice<Facing>(Field(portal, "exitFacing"), "exitFacing", facings);
        pair.color = Color(Field(portal, "color"));
        if (pair.entryCell == pair.exitCell || !IsRouteTile(grid.At(pair.entryCell).kind) ||
            !IsRouteTile(grid.At(pair.exitCell).kind)) Invalid("portals", "endpoints must be distinct route cells");
        for (const auto& other : cfg.portals) {
            if (other.id == pair.id || other.entryCell == pair.entryCell || other.entryCell == pair.exitCell ||
                other.exitCell == pair.entryCell || other.exitCell == pair.exitCell) Invalid("portals", "duplicate endpoint or id");
        }
        cfg.portals.push_back(pair);
    }
    for (const auto& prop : As<Json::Array>(Field(root, "fungiProps"), "fungiProps")) {
        const auto& offset = Array(Field(prop, "offsetXZ"), "offsetXZ", 2);
        cfg.fungiProps.push_back({
            Choice<FungiKind>(Field(prop, "kind"), "fungi kind", fungiKinds), Cell(Field(prop, "cell"), "cell", grid),
            {Scalar(offset[0], "offsetX", -1, 1), Scalar(offset[1], "offsetZ", -1, 1)},
            Scalar(Field(prop, "scale"), "scale", 0.001, 16), Scalar(Field(prop, "yawRad"), "yawRad", -100, 100),
            Color(Field(prop, "color")), As<bool>(Field(prop, "emitPointLight"), "emitPointLight")});
    }
    const auto& atmosphere = Field(root, "defaultAtmosphere");
    cfg.defaultAtmosphere = {
        Scalar(Field(atmosphere, "sunElevation"), "sunElevation", -5, 90),
        Scalar(Field(atmosphere, "sunAzimuth"), "sunAzimuth", 0, 360),
        Choice<EnvironmentState>(Field(atmosphere, "environment"), "environment", environments),
        As<bool>(Field(atmosphere, "springsEnabled"), "springsEnabled"),
        As<bool>(Field(atmosphere, "overrideFogDensity"), "overrideFogDensity"),
        Scalar(Field(atmosphere, "fogDensity"), "fogDensity", 0, 5)};
    if (!RouteField(grid, cfg.goalCell, {}, std::nullopt, cfg.portals).ReachesGoal(cfg.entryCell)) {
        Invalid("tiles", "entry cannot reach the goal");
    }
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
    constexpr const char* kinds[]{"ground", "build", "path", "start", "goal", "obstacle", "pit"};
    constexpr const char* effects[]{"none", "originium", "heal", "haste"};
    constexpr const char* facings[]{"north", "east", "south", "west"};
    constexpr const char* fungi[]{"jelly", "stained_glass", "cluster"};
    constexpr const char* envs[]{"normal", "tide", "darkness", "freeze", "originium_storm"};
    std::ostringstream os;
    os.imbue(std::locale::classic());
    os << std::boolalpha << std::setprecision(std::numeric_limits<float>::max_digits10);
    os << "{\n  \"id\": ";
    if (cfg.id == LevelId::Custom) WriteString(os, cfg.customId);
    else WriteString(os, cfg.id == LevelId::Classic ? "classic" : "fungi_dam");
    os << ",\n  \"name\": ";
    WriteString(os, cfg.name);
    os << ",\n  \"cols\": " << grid.CellsX() << ",\n  \"rows\": " << grid.CellsZ() << ",\n  \"entryCell\": ";
    WriteCell(os, cfg.entryCell);
    os << ",\n  \"goalCell\": ";
    WriteCell(os, cfg.goalCell);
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
    const auto cells = [&](const auto& values) { WriteList(os, values, [&](TileCoord c) { WriteCell(os, c); }); };
    os << ",\n  \"springs\": ";
    cells(springs);
    os << ",\n  \"pillars\": ";
    cells(cfg.pillarCells);
    os << ",\n  \"resonanceSeeds\": ";
    cells(cfg.resonanceSeeds);
    os << ",\n  \"fungiProps\": ";
    WriteList(os, cfg.fungiProps, [&](const FungiPropSpec& f) {
        os << "{\"kind\": \"" << fungi[static_cast<int>(f.kind)] << "\", \"cell\": ";
        WriteCell(os, f.cell);
        os << ", \"offsetXZ\": [" << f.offsetXZ.x << ", " << f.offsetXZ.y << "], \"scale\": " << f.scale
           << ", \"yawRad\": " << f.yawRad << ", \"color\": ";
        WriteColor(os, f.color);
        os << ", \"emitPointLight\": " << f.emitPointLight << '}';
    });
    const auto& a = cfg.defaultAtmosphere;
    os << ",\n  \"defaultAtmosphere\": {\n    \"sunElevation\": " << a.sunElevation
       << ",\n    \"sunAzimuth\": " << a.sunAzimuth << ",\n    \"environment\": \""
       << envs[static_cast<int>(a.environment)] << "\",\n    \"springsEnabled\": " << a.springsEnabled
       << ",\n    \"overrideFogDensity\": " << a.overrideFogDensity << ",\n    \"fogDensity\": " << a.fogDensity
       << "\n  }\n}\n";
    return os.str();
}

std::vector<LevelFile> DiscoverLevelFiles(const std::filesystem::path& directory) {
    std::vector<LevelFile> entries{
        {"classic", "经典试验场", LevelId::Classic, LevelJsonPath(directory, LevelId::Classic)},
        {"fungi_dam", "灰蕈旧水坝", LevelId::FungiOldDam, LevelJsonPath(directory, LevelId::FungiOldDam)}};
    std::error_code error;
    std::filesystem::directory_iterator it(directory, error), end;
    while (!error && it != end) {
        const auto path = it->path();
        std::error_code typeError;
        if (path.extension() == ".json" && it->is_regular_file(typeError)) {
            try {
                const auto key = CustomLevelKey(path.stem().u8string());
                const auto source = ReadLevelJson(path);
                if (source) {
                    const auto parsed = ParseLevelJson(*source, LevelId::Custom);
                    entries.push_back({key, parsed.config.name + " (" + key + ")", LevelId::Custom, path});
                }
            } catch (const std::runtime_error&) {
                // Invalid external drafts cannot enter the play list.
            }
        }
        it.increment(error);
    }
    std::sort(entries.begin() + 2, entries.end(), [](const LevelFile& a, const LevelFile& b) { return a.key < b.key; });
    return entries;
}

std::string SaveCustomLevel(const std::filesystem::path& directory, const LevelData& level, std::string_view filename) {
    const auto key = CustomLevelKey(filename);
    auto saved = level;
    saved.config.id = LevelId::Custom;
    saved.config.customId = key;
    const auto text = SerializeLevelJson(saved);
    ParseLevelJson(text, LevelId::Custom);

    std::filesystem::create_directories(directory);
    const auto destination = directory / (key + ".json");
    const auto pending = directory / (key + ".json.editor-tmp");
    if (std::filesystem::exists(pending)) throw std::runtime_error("An unfinished editor save already exists.");
    try {
        std::ofstream out(pending, std::ios::binary);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.close();
        if (!out) throw std::runtime_error("Could not write the level file.");
        std::filesystem::rename(pending, destination);
    } catch (...) {
        std::error_code ignored;
        std::filesystem::remove(pending, ignored);
        throw;
    }
    return key;
}
