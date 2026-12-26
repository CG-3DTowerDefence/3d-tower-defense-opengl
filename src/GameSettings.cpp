#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "GameSettings.h"
#include "BattleAudio.h"
#include "RenderPipeline.h"
#include <GLFW/glfw3.h>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>

namespace {
namespace fs = std::filesystem;

struct Preferences {
    int window = 0, resolution = 0, vsync = 1;
    int quality = 2, scale = 100, aa = 2, bloom = 1, reflections = 1, fog = 1, blur = 1;
    int master = 100, music = 60, effects = 100, musicOn = 1, effectsOn = 1;
    int pan = 100, orbit = 100, zoom = 100;
};

struct Field {
    const char* key;
    int Preferences::*member;
    int low, high;
};

// The v1 file is an ordered set of integer key/value pairs. Validate the whole
// document before applying even one option (especially display mode).
constexpr Field fields[] = {
    {"window", &Preferences::window, 0, 2}, {"resolution", &Preferences::resolution, 0, 3},
    {"vsync", &Preferences::vsync, 0, 1}, {"quality", &Preferences::quality, 0, 3},
    {"scale", &Preferences::scale, 0, 100}, {"aa", &Preferences::aa, 0, 2},
    {"bloom", &Preferences::bloom, 0, 1}, {"reflections", &Preferences::reflections, 0, 1},
    {"fog", &Preferences::fog, 0, 1}, {"blur", &Preferences::blur, 0, 1},
    {"master", &Preferences::master, 0, 100}, {"music", &Preferences::music, 0, 100},
    {"effects", &Preferences::effects, 0, 100}, {"musicOn", &Preferences::musicOn, 0, 1},
    {"effectsOn", &Preferences::effectsOn, 0, 1}, {"pan", &Preferences::pan, 25, 200},
    {"orbit", &Preferences::orbit, 25, 200}, {"zoom", &Preferences::zoom, 25, 200}
};

bool Parse(std::string_view data, Preferences& prefs) {
    if (data.substr(0, 3) == "\xEF\xBB\xBF") data.remove_prefix(3);
    Preferences parsed;
    for (const auto& field : fields) {
        const auto end = data.find('\n');
        auto row = data.substr(0, end);
        if (!row.empty() && row.back() == '\r') row.remove_suffix(1);
        const auto split = row.find('=');
        if (split == std::string_view::npos || row.substr(0, split) != field.key) return false;
        const char* last = row.data() + row.size();
        int value = 0;
        const auto result = std::from_chars(row.data() + split + 1, last, value);
        if (result.ec != std::errc{} || result.ptr != last || value < field.low || value > field.high)
            return false;
        parsed.*field.member = value;
        data.remove_prefix(end == std::string_view::npos ? data.size() : end + 1);
    }
    if (!data.empty() || (parsed.scale != 0 && parsed.scale != 50 && parsed.scale != 75 && parsed.scale != 100))
        return false;
    if (parsed.quality == 0 && (parsed.aa == 2 || parsed.reflections || parsed.fog || parsed.blur)) return false;
    prefs = parsed;
    return true;
}

fs::path ConfigPath() {
    std::array<wchar_t, 32768> folder{};
    const DWORD count = GetEnvironmentVariableW(L"LOCALAPPDATA", folder.data(), static_cast<DWORD>(folder.size()));
    if (!count || count >= folder.size()) return {};
    fs::path root(folder.data());
    if (!root.is_absolute()) return {};
    return root / L"3DTowerDefence" / L"settings-v1.ini";
}

enum class LoadResult { Missing, Invalid, Ok };

LoadResult Load(const fs::path& file, Preferences& prefs) {
    if (file.empty()) return LoadResult::Missing;
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND
            ? LoadResult::Missing : LoadResult::Invalid;
    }
    std::array<char, 4097> bytes{};
    DWORD count = 0;
    const BOOL ok = ReadFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr);
    CloseHandle(h);
    if (!ok || count >= bytes.size() || !Parse({bytes.data(), count}, prefs)) return LoadResult::Invalid;
    return LoadResult::Ok;
}

bool Save(const fs::path& file, const Preferences& prefs) {
    if (file.empty()) return false;
    std::error_code error;
    fs::create_directories(file.parent_path(), error);
    if (error) return false;

    std::array<char, 4096> bytes{};
    size_t used = 0;
    for (const auto& field : fields) {
        const int n = std::snprintf(bytes.data()+used, bytes.size()-used, "%s=%d\n", field.key, prefs.*field.member);
        if (n < 0 || static_cast<size_t>(n) >= bytes.size()-used) return false;
        used += static_cast<size_t>(n);
    }
    // A unique sibling keeps interrupted or concurrent writes off the live file.
    auto temp = file;
    temp += L"." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(GetTickCount64()) + L".tmp";
    HANDLE h = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD count = 0;
    const bool written = WriteFile(h, bytes.data(), static_cast<DWORD>(used), &count, nullptr) &&
                         count == used && FlushFileBuffers(h);
    const BOOL closed = CloseHandle(h);
    if (written && closed && MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    DeleteFileW(temp.c_str());
    return false;
}

float Percent(int value) { return static_cast<float>(value) * .01f; }

void SetQuality(Preferences& p, int level) {
    p.quality = level;
    p.scale = level == 1 ? 75 : (level == 2 && !PreferNativeHighRenderScale() ? 0 : 100);
    p.aa = level == 0 ? 0 : level == 1 ? 1 : 2;
    p.bloom = level != 0;
    p.reflections = p.fog = p.blur = level >= 2;
}

Preferences Defaults() {
    Preferences p;
    SetQuality(p, 2);
    return p;
}

bool GraphicsChanged(const Preferences& a, const Preferences& b) {
    return a.quality != b.quality || a.scale != b.scale || a.aa != b.aa || a.bloom != b.bloom ||
           a.reflections != b.reflections || a.fog != b.fog || a.blur != b.blur;
}

void ApplyGraphics(RenderSettings& r, const Preferences& p) {
    const bool overrideDensity = r.volumetric.overrideEnvDensity;
    ApplyQualityPreset(r, p.quality == 0 ? QualityPreset::Legacy :
                          p.quality == 3 ? QualityPreset::ShowcaseUltra : QualityPreset::HighPerformance);
    r.volumetric.overrideEnvDensity = overrideDensity;
    r.autoRenderScale = p.scale == 0;
    r.renderScale = p.scale ? Percent(p.scale) : 1.f;
    r.aaMode = static_cast<AaMode>(p.aa);
    r.fxaa.enabled = r.aaMode == AaMode::Fxaa;
    r.bloom.enabled = p.bloom != 0;
    r.ssr.opaqueEnabled = r.ssr.waterEnabled = p.reflections != 0;
    r.volumetric.mode = p.fog ? VolumetricMode::Froxel3D : VolumetricMode::Off;
    r.motionBlur.enabled = p.blur != 0;
}

bool ReadAudio(Preferences& p, const BattleAudio& audio) {
    const auto old = p;
    p.master = audio.MasterVolume();
    p.music = audio.MusicVolume();
    p.effects = audio.EffectsVolume();
    p.musicOn = audio.MusicEnabled();
    p.effectsOn = audio.EffectsEnabled();
    return p.master != old.master || p.music != old.music || p.effects != old.effects ||
           p.musicOn != old.musicOn || p.effectsOn != old.effectsOn;
}

void ApplyAudio(BattleAudio& audio, const Preferences& p) {
    if (audio.MasterVolume() != p.master) audio.SetMasterVolume(p.master);
    if (audio.MusicVolume() != p.music) audio.SetMusicVolume(p.music);
    if (audio.EffectsVolume() != p.effects) audio.SetEffectsVolume(p.effects);
    if (audio.MusicEnabled() != (p.musicOn != 0)) audio.ToggleMusic();
    if (audio.EffectsEnabled() != (p.effectsOn != 0)) audio.ToggleEffects();
}

constexpr std::array<int, 4> widths{1280, 1600, 1920, 2560};
void ApplyWindow(GLFWwindow* window, const Preferences& p) {
    GLFWmonitor* monitor = glfwGetPrimaryMonitor();
    if (!monitor) return;
    const GLFWvidmode* native = glfwGetVideoMode(monitor);
    if (!native) return;
    const auto mode = *native;
    if (glfwGetWindowAttrib(window, GLFW_MAXIMIZED)) glfwRestoreWindow(window);
    if (p.window == 2) {
        glfwSetWindowMonitor(window, monitor, 0, 0, mode.width, mode.height, mode.refreshRate);
    } else {
        int x = 0, y = 0, w = mode.width, h = mode.height;
        if (p.window == 1) {
            glfwGetMonitorPos(monitor, &x, &y);
        } else {
            int areaW = 0, areaH = 0;
            glfwGetMonitorWorkarea(monitor, &x, &y, &areaW, &areaH);
            w = std::clamp(widths[static_cast<size_t>(p.resolution)], 640, std::max(640, areaW-32));
            h = std::clamp(w * 9 / 16, 360, std::max(360, areaH-80));
            w = h * 16 / 9;
            x += (areaW-w)/2;
            y += (areaH-h)/2;
        }
        glfwSetWindowAttrib(window, GLFW_DECORATED, p.window == 0);
        glfwSetWindowAttrib(window, GLFW_RESIZABLE, p.window == 0);
        glfwSetWindowMonitor(window, nullptr, x, y, w, h, GLFW_DONT_CARE);
    }
}

constexpr ImU32 ink = IM_COL32(241,248,255,255);
constexpr ImU32 dim = IM_COL32(167,193,210,255);
constexpr ImU32 cyan = IM_COL32(78,222,247,255);
constexpr ImU32 dark = IM_COL32(6,19,30,255);
constexpr ImU32 tile = IM_COL32(28,49,67,242);
constexpr ImU32 hover = IM_COL32(45,84,105,255);
constexpr ImU32 line = IM_COL32(135,180,209,55);
constexpr ImU32 amber = IM_COL32(255,180,85,255);

bool Press(ImGuiKey key) { return ImGui::IsKeyPressed(key, false); }

// Anchor to the same 16:9 safe area as CampaignMenu on both wide and tall displays.
struct Panel {
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    ImVec2 size = ImGui::GetIO().DisplaySize;
    float scale = std::min(size.x/1280.f, size.y/720.f);
    ImFont* bold;
    int& drag;

    Panel(ImFont* font, int& slider) : bold(font), drag(slider) {}

    ImVec2 P(float x, float y) const { return {size.x*.5f + (x-640)*scale, size.y*.5f + (y-360)*scale}; }
    void Rect(float x, float y, float w, float h, ImU32 color) const {
        draw->AddRectFilled(P(x,y), P(x+w,y+h), color);
    }
    void Text(float x, float y, float px, const char* text, ImU32 color = ink, bool heavy = false) const {
        draw->AddText(heavy ? bold : ImGui::GetFont(), std::round(px*scale), P(x,y), color, text);
    }
    bool Over(float x, float y, float w, float h) const {
        if (!ImGui::IsMouseHoveringRect(P(x,y), P(x+w,y+h), false)) return false;
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        return true;
    }
    bool Button(float x, float y, float w, float h, const char* label, bool selected = false) const {
        const bool over = Over(x,y,w,h);
        Rect(x,y,w,h,selected ? (over ? ink : cyan) : over ? hover : tile);
        const float fontSize = h >= 46.f ? 20.f : 17.f;
        const float width = bold->CalcTextSizeA(std::round(fontSize*scale),10000.f,0.f,label).x / scale;
        Text(x+(w-width)*.5f,y+(h-fontSize)*.5f-1.f,fontSize,label,selected ? dark : ink,true);
        return over && ImGui::IsMouseClicked(0);
    }
    void Label(float y, const char* name) const {
        Text(418,y+7,19,name);
        Rect(418,y+44,736,1,line);
    }
    bool Select(float y, const char* name, int& selected, std::initializer_list<const char*> items) const {
        Label(y,name);
        const float step = 478.f / static_cast<float>(items.size());
        int index = 0;
        bool clicked = false;
        for (const char* item : items) {
            const float x = 680.f + step * static_cast<float>(index);
            if (Button(x,y,step-4,34,item,selected == index)) {
                selected = index;
                clicked = true;
            }
            ++index;
        }
        return clicked;
    }
    void Switch(float y, const char* name, int& value) const {
        Label(y,name);
        if (Button(1042,y,112,34,value ? "开启" : "关闭",value != 0)) value = !value;
    }
    void Slider(float y, const char* name, int id, int& value, int low, int high) const {
        Label(y,name);
        const bool over = Over(720,y,313,36);
        if (over && ImGui::IsMouseClicked(0)) drag = id;
        if (drag == id) {
            const float t = std::clamp((ImGui::GetMousePos().x - P(730,y).x)/(293.f*scale),0.f,1.f);
            value = low + static_cast<int>(std::round(t * static_cast<float>(high-low)));
        }
        if (Button(680,y,34,34,"-")) value = std::max(low,value-5);
        if (Button(1120,y,34,34,"+")) value = std::min(high,value+5);
        const float fill = 293.f * static_cast<float>(value-low) / static_cast<float>(high-low);
        Rect(730,y+15,293,4,hover);
        Rect(730,y+15,fill,4,cyan);
        draw->AddCircleFilled(P(730+fill,y+17),(drag == id || over ? 8.f : 6.f)*scale,ink);
        char label[12];
        std::snprintf(label,sizeof(label),"%d%%",value);
        Text(1046,y+7,17,label,ink,true);
    }
};

void DisplayPage(const Panel& c, Preferences& p) {
    c.Select(157,"显示模式",p.window,{"窗口","无边框","全屏"});
    if (p.window == 0) {
        c.Select(220,"窗口分辨率",p.resolution,{"1280×720","1600×900","1920×1080","2560×1440"});
    } else {
        c.Label(220,"显示分辨率");
        c.Text(680,227,18,"跟随主显示器分辨率",dim);
    }
    c.Switch(283,"垂直同步",p.vsync);
    int index = p.scale == 0 ? 0 : p.scale == 50 ? 1 : p.scale == 75 ? 2 : 3;
    const int scales[] = {0,50,75,100};
    if (c.Select(346,"渲染比例",index,{"自动","50%","75%","100%"})) p.scale = scales[index];
    c.Text(418,438,17,"降低渲染比例可减轻显卡负载，菜单和战斗界面仍以原分辨率显示。",dim);
    c.Text(418,473,17,"窗口会根据桌面可用空间自动缩小。",dim);
}

void GraphicsPage(const Panel& c, Preferences& p) {
    if (c.Select(157,"基础画质",p.quality,{"轻量","均衡","高画质","极致"})) SetQuality(p,p.quality);
    if (p.quality == 0)
        c.Select(212,"抗锯齿",p.aa,{"关闭","FXAA"});
    else
        c.Select(212,"抗锯齿",p.aa,{"关闭","FXAA","TAA"});
    c.Switch(267,"泛光",p.bloom);
    if (p.quality != 0) {
        c.Switch(322,"屏幕空间反射",p.reflections);
        c.Switch(377,"体积雾",p.fog);
        c.Switch(432,"动态模糊",p.blur);
    } else {
        c.Text(418,335,17,"轻量模式使用传统渲染，关闭时域抗锯齿、反射、体积雾和动态模糊。",dim);
    }
    c.Text(418,508,17,"切换基础画质会同步更新渲染比例与特效，可再单独调整。",dim);
}

void SoundPage(const Panel& c, Preferences& p) {
    c.Slider(157,"游戏总音量",1,p.master,0,100);
    c.Slider(223,"关卡配乐",2,p.music,0,100);
    c.Slider(289,"战斗音效",3,p.effects,0,100);
    c.Switch(355,"播放配乐    F6",p.musicOn);
    c.Switch(421,"播放音效    F7",p.effectsOn);
    c.Text(418,508,17,"主菜单可实时试听。F8 派对音乐独立播放，不受这里的音量控制。",dim);
}

void ControlsPage(const Panel& c, Preferences& p) {
    c.Slider(157,"镜头平移速度",4,p.pan,25,200);
    c.Slider(223,"鼠标旋转灵敏度",5,p.orbit,25,200);
    c.Slider(289,"镜头缩放速度",6,p.zoom,25,200);
    c.Text(418,381,16,"镜头操作",cyan,true);
    c.Text(418,418,18,"W A S D    平移                       鼠标右键或中键拖动    旋转",dim);
    c.Text(418,456,18,"Q / E  或滚轮    缩放              F    返回全景",dim);
}
} // namespace

struct GameSettings::State {
    GLFWwindow* window;
    RenderSettings& render;
    BattleAudio& audio;
    fs::path file = ConfigPath();
    Preferences current = Defaults(), draft{};
    ImFont* bold;
    int tab = 0, drag = 0;
    bool active = false, applyDisplay = false;
    bool invalid = false, saveFailed = false;
    double saveAfter = -1;

    State(GLFWwindow* w, RenderSettings& r, BattleAudio& a) : window(w), render(r), audio(a) {
        ImFontConfig config;
        config.Flags |= ImFontFlags_NoLoadError;
        bold = ImGui::GetIO().Fonts->AddFontFromFileTTF("C:/Windows/Fonts/msyhbd.ttc",24.f,&config);
        if (!bold) bold = ImGui::GetIO().FontDefault;
        const auto result = Load(file,current);
        invalid = result == LoadResult::Invalid;
        if (result == LoadResult::Ok) {
            ApplyGraphics(render,current);
            ApplyAudio(audio,current);
            if (current.window || current.resolution) ApplyWindow(window,current);
            glfwSwapInterval(current.vsync);
        }
    }

    void Store() {
        saveAfter = -1;
        saveFailed = !Save(file,current);
        if (saveFailed) std::fputs("[Settings] Could not save settings. Using session values.\n",stderr);
        else invalid = false;
    }
};

GameSettings::GameSettings(GLFWwindow* window, RenderSettings& render, BattleAudio& audio)
    : m_state(std::make_unique<State>(window,render,audio)) {}

GameSettings::~GameSettings() {
    auto& s = *m_state;
    if ((!s.active && ReadAudio(s.current,s.audio)) || s.saveAfter >= 0) s.Store();
}

void GameSettings::Tick() {
    auto& s = *m_state;
    if (s.applyDisplay) {
        ApplyWindow(s.window,s.current);
        glfwSwapInterval(s.current.vsync);
        s.applyDisplay = false;
    }
    if (s.active) return;
    // Coalesce changes made by hotkeys and the quick volume slider.
    if (ReadAudio(s.current,s.audio)) s.saveAfter = glfwGetTime()+.75;
    if (s.saveAfter >= 0 && glfwGetTime() >= s.saveAfter) s.Store();
}

void GameSettings::Open() {
    auto& s = *m_state;
    if (s.active) return;
    if (ReadAudio(s.current,s.audio)) s.saveAfter = glfwGetTime()+.75;
    if (s.saveAfter >= 0) s.Store();
    s.draft = s.current;
    s.tab = 0;
    s.drag = 0;
    s.active = true;
}

bool GameSettings::Active() const { return m_state->active; }
float GameSettings::PanSpeed() const { return Percent(m_state->current.pan); }
float GameSettings::OrbitSpeed() const { return Percent(m_state->current.orbit); }
float GameSettings::ZoomSpeed() const { return Percent(m_state->current.zoom); }

bool GameSettings::Draw() {
    auto& s = *m_state;
    if (!s.active) return false;
    auto& p = s.draft;
    if (!ImGui::IsMouseDown(0)) s.drag = 0;
    const Panel c(s.bold ? s.bold : ImGui::GetFont(),s.drag);
    if (c.scale <= 0) return false;
    c.draw->AddRectFilled({0,0},c.size,IM_COL32(1,7,14,176));
    c.Rect(64,46,1152,628,IM_COL32(6,18,30,239));
    c.Rect(64,46,302,628,IM_COL32(10,28,44,235));
    c.Rect(96,85,36,4,cyan);
    c.Text(96,105,39,"游戏设置",ink,true);

    constexpr const char* titles[] = {"屏幕显示","画面质量","声音设置","镜头控制"};
    constexpr const char* labels[] = {"01     显示","02     画质","03     声音","04     操作"};
    const bool prev = Press(ImGuiKey_UpArrow) || Press(ImGuiKey_W);
    const bool next = Press(ImGuiKey_DownArrow) || Press(ImGuiKey_S) || Press(ImGuiKey_Tab);
    if (prev || next) s.tab = (s.tab + (prev ? 3 : 1)) % 4;
    for (int i = 0; i < 4; ++i) {
        if (c.Button(96,198.f+static_cast<float>(i)*65.f,238,56,labels[i],i == s.tab)) s.tab = i;
    }
    c.Text(96,501,16,"W / S     切换分类",dim);
    c.Text(96,534,16,"Esc        取消并返回",dim);
    c.Text(418,82,30,titles[s.tab],ink,true);
    c.Rect(418,132,736,1,line);
    c.Rect(418,130,42,3,cyan);

    if (Press(ImGuiKey_F6)) p.musicOn = !p.musicOn;
    if (Press(ImGuiKey_F7)) p.effectsOn = !p.effectsOn;
    if (Press(ImGuiKey_Equal) || Press(ImGuiKey_KeypadAdd)) p.music = std::min(100,p.music+5);
    if (Press(ImGuiKey_Minus) || Press(ImGuiKey_KeypadSubtract)) p.music = std::max(0,p.music-5);
    switch (s.tab) {
    case 0: DisplayPage(c,p); break;
    case 1: GraphicsPage(c,p); break;
    case 2: SoundPage(c,p); break;
    case 3: ControlsPage(c,p); break;
    }
    c.Rect(418,572,736,1,line);
    if (s.saveFailed) c.Text(418,612,16,"无法保存，设置仅在本次运行有效。",amber);
    else if (s.invalid) c.Text(418,612,16,"配置无效，已使用默认设置。",amber);
    else c.Text(418,612,16,"保存后立即应用并记住设置。",dim);
    if (c.Button(96,596,238,50,"恢复默认")) p = Defaults();
    if (c.Button(798,596,126,50,"取消") || Press(ImGuiKey_Escape) || ImGui::IsMouseClicked(1)) {
        ApplyAudio(s.audio,s.current);
        s.active = false;
        return false;
    }
    ApplyAudio(s.audio,p);
    if (!c.Button(938,596,216,50,"保存并返回",true) && !Press(ImGuiKey_Enter) && !Press(ImGuiKey_KeypadEnter))
        return false;

    s.applyDisplay = p.window != s.current.window || (p.window == 0 && p.resolution != s.current.resolution);
    if (!s.applyDisplay && p.vsync != s.current.vsync) glfwSwapInterval(p.vsync);
    const bool graphics = GraphicsChanged(p,s.current);
    if (graphics) ApplyGraphics(s.render,p);
    s.current = p;
    s.Store();
    // On failure keep the page visible so the player sees the warning, can
    // retry saving, or use Esc to continue with the already applied settings.
    s.active = s.saveFailed;
    return graphics || s.applyDisplay;
}
