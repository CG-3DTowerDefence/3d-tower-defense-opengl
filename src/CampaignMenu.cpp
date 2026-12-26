#include "CampaignMenu.h"

#include "Camera.h"
#include "Game.h"
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
constexpr ImU32 white = IM_COL32(243, 249, 252, 255);
constexpr ImU32 muted = IM_COL32(178, 201, 212, 255);
constexpr ImU32 cyan = IM_COL32(78, 222, 247, 255);
constexpr ImU32 amber = IM_COL32(255, 178, 82, 255);
constexpr ImU32 dark = IM_COL32(6, 19, 30, 255);
constexpr ImU32 rule = IM_COL32(190, 221, 237, 70);

const char* Location(AtmospherePreset preset) {
    switch (preset) {
        case AtmospherePreset::DuskRuins: return "暮色庭院";
        case AtmospherePreset::TidalDam: return "潮汐灯塔";
        case AtmospherePreset::NeonRainNight: return "霓虹天台";
        case AtmospherePreset::FrozenTundra: return "极地冻原";
        case AtmospherePreset::ClearDaylight: return "轨道空间站";
        default: return "战术沙盘";
    }
}

bool Press(ImGuiKey key) { return ImGui::IsKeyPressed(key, false); }

// Center a 1280 x 720 safe area. Gradients extend through any letterbox margins.
struct Canvas {
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    ImVec2 size = ImGui::GetIO().DisplaySize;
    float scale = std::min(size.x / 1280.f, size.y / 720.f);
    ImFont* bold;

    explicit Canvas(ImFont* font) : bold(font) {}
    ImVec2 P(float x, float y) const {
        return {size.x * .5f + (x - 640.f) * scale, size.y * .5f + (y - 360.f) * scale};
    }
    void Rect(float x, float y, float w, float h, ImU32 c) const {
        draw->AddRectFilled(P(x,y), P(x+w,y+h), c);
    }
    void Line(float x, float y, float u, float v, ImU32 c, float thickness = 1.f) const {
        draw->AddLine(P(x,y), P(u,v), c, std::max(1.f, thickness * scale));
    }
    void Text(float x, float y, float px, ImU32 color, const char* label,
              bool heavy = false, float width = 1000.f) const {
        auto* font = heavy ? bold : ImGui::GetFont();
        draw->PushClipRect(P(x-1,y-2), P(x+width,y+px*1.65f), true);
        draw->AddText(font, std::round(px*scale), P(x,y), color, label);
        draw->PopClipRect();
    }
    bool Hover(float x, float y, float w, float h) const {
        const bool over = ImGui::IsMouseHoveringRect(P(x,y), P(x+w,y+h), false);
        if (over) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        return over;
    }
    void Shade(bool stages) const {
        const ImU32 left = IM_COL32(4,13,24,253), mid = IM_COL32(5,16,29,218);
        const ImU32 right = IM_COL32(4,13,24,16), bottom = IM_COL32(3,11,20,237);
        const float split = P(stages ? 425.f : 397.f,0).x;
        draw->AddRectFilledMultiColor({0,0},{split,size.y},left,mid,mid,left);
        draw->AddRectFilledMultiColor({split,0},{P(948,0).x,size.y},mid,right,right,mid);
        draw->AddRectFilledMultiColor({0,P(0,stages ? 370.f : 510.f).y},
                                      {size.x,P(0,672).y},0,0,bottom,bottom);
        draw->AddRectFilled({0,P(0,672).y},size,bottom);
        draw->AddRectFilledMultiColor({0,0},{size.x,P(0,140).y},
                                      IM_COL32(3,11,20,142),IM_COL32(3,11,20,142),0,0);
    }
    void Brand() const {
        // Three crenellations inside the outline of a shield.
        Line(67,43,67,66,cyan,3); Line(67,66,85,78,cyan,3);
        Line(85,78,103,66,cyan,3); Line(103,66,103,43,cyan,3);
        Rect(74,46,5,15,white); Rect(82,39,6,28,white); Rect(91,46,5,15,white);
        Text(120,47,19,white,"3D  TOWER  DEFENSE",true);
    }
    void Arrow(float x, float y, ImU32 color) const {
        Line(x-22,y,x,y,color,2); Line(x-8,y-8,x,y,color,2); Line(x-8,y+8,x,y,color,2);
    }
    bool Button(float x, float y, float w, const char* text, bool selected, bool primary) const {
        const bool over = Hover(x,y,w,58);
        const ImU32 ink = primary ? dark : white;
        Rect(x,y,w,58,primary ? (over ? white : cyan) :
             (over || selected ? IM_COL32(37,82,103,242) : IM_COL32(22,39,54,225)));
        if (selected || over) Rect(x-8,y,3,58,primary ? white : cyan);
        Text(x+24,y+14,23,ink,text,true);
        if (primary || over || selected) Arrow(x+w-24,y+29,ink);
        return over && ImGui::IsMouseClicked(0);
    }
    void Stat(float x, float y, const char* label, int value) const {
        char buf[24];
        std::snprintf(buf,sizeof(buf),"%02d",value);
        Text(x,y,16,muted,label);
        Text(x,y+22,32,white,buf,true);
    }
};
} // namespace

CampaignMenu::CampaignMenu() {
    ImFontConfig config;
    config.Flags |= ImFontFlags_NoLoadError;
    m_bold = ImGui::GetIO().Fonts->AddFontFromFileTTF("C:/Windows/Fonts/msyhbd.ttc", 24.f, &config);
    if (!m_bold) m_bold = ImGui::GetIO().FontDefault;
}

void CampaignMenu::Open(Page page) {
    m_page = page;
    m_draggingVolume = false;
    m_focus = 0;
}

void CampaignMenu::FramePreview(Camera& camera, const Game& game, float aspect) const {
    const bool home = m_page == Page::Home;
    const float t = game.SimTime();
    const float angle = home ? .62f + .085f * std::sin(t * .13f) : .26f;
    const float pitch = home ? .46f : .95f;
    const glm::vec3 back{std::sin(angle),0.f,std::cos(angle)};
    const glm::vec3 right{back.z,0.f,-back.x};
    const float span = std::max(float(game.Grid().CellsX()),float(game.Grid().CellsZ()) * 1.24f);
    const float distance = span * (home ? .88f : 1.29f) * std::max(1.f, 1.72f/aspect);
    const glm::vec3 center = (game.Grid().Min()+game.Grid().Max()) * .5f;
    const auto target = glm::vec3{center.x,home ? .94f : -.35f,center.z}
                      - right * (distance * .235f);
    camera.SetCinematicPose(target + distance * (back * std::cos(pitch) +
                            glm::vec3{0.f,std::sin(pitch),0.f}), target, 0.f);
}

CampaignMenu::Request CampaignMenu::Draw(const Game& game, const std::vector<LevelFile>& levels,
                                         const LevelFile* active, bool playtest, const char* error,
                                         bool music, bool effects, int musicPercent) {
    const Canvas c(m_bold);
    c.Shade(m_page == Page::Stages);
    c.Brand();
    if (error) c.Text(580,48,20,amber,error,true);
    const bool enter = Press(ImGuiKey_Enter) || Press(ImGuiKey_KeypadEnter) || Press(ImGuiKey_Space);
    const bool back = Press(ImGuiKey_Escape) || ImGui::IsMouseClicked(1);
    const bool up = Press(ImGuiKey_UpArrow) || Press(ImGuiKey_W);
    const bool down = Press(ImGuiKey_DownArrow) || Press(ImGuiKey_S);
    const auto& name = game.Level().EffectiveDisplayName();
    const auto location = Location(game.Level().defaultAtmosphere.preset);
    Request request;
    if (m_page == Page::Stages) {
        const auto it = std::find_if(levels.begin(), levels.end(), [&](const LevelFile& f) {
            return active && f.key == active->key;
        });
        const int count = static_cast<int>(levels.size());
        const int current = it == levels.end() ? -1 : static_cast<int>(it-levels.begin());
        c.Text(66,116,43,white,"选择关卡",true);
        c.Text(284,139,15,cyan,"STAGES",true);
        const int first = std::clamp(current-2,0,std::max(0,count-5));
        for (int i = first; i < std::min(first+5,count); ++i) {
            const auto& f = levels[static_cast<std::size_t>(i)];
            const float y = 199.f + 76.f * float(i-first);
            const bool selected = i == current;
            const bool hover = c.Hover(68,y,355,65);
            c.Rect(68,y,355,65,selected ? cyan : hover ? IM_COL32(39,78,96,255) : IM_COL32(18,34,49,228));
            char number[24];
            if (f.readOnly) std::snprintf(number,sizeof(number),"%02zu",f.builtinNumber);
            else std::snprintf(number,sizeof(number),"EX");
            c.Text(88,y+18,22,selected ? dark : cyan,number,true);
            c.Text(143,y+16,24,selected ? dark : white,f.displayName.c_str(),true,227);
            if (selected) c.Arrow(402,y+32,dark);
            if (hover && !selected && ImGui::IsMouseClicked(0))
                request = {Action::Preview,static_cast<std::size_t>(i)};
            if (hover && selected && ImGui::IsMouseDoubleClicked(0)) request = {Action::Start};
        }
        const float wheel = ImGui::GetIO().MouseWheel;
        int step = (down || Press(ImGuiKey_RightArrow) || wheel < 0.f) ? 1 :
                   (up || Press(ImGuiKey_LeftArrow) || wheel > 0.f) ? -1 : 0;
        if (count > 5) {
            c.Text(70,586,16,muted,"滚轮切换关卡");
            if (c.Hover(292,578,60,38) && ImGui::IsMouseClicked(0)) step = -1;
            if (c.Hover(362,578,60,38) && ImGui::IsMouseClicked(0)) step = 1;
            c.Text(296,582,20,cyan,"上一关"); c.Text(365,582,20,cyan,"下一关");
        }
        if (step && count) request = {Action::Preview,static_cast<std::size_t>((current+step+count)%count)};
        if (current >= 0) {
            c.Text(522,502,18,cyan,location,true);
            if (game.Level().id == LevelId::Builtin && game.Level().customId == kBossChallengeId)
                c.Text(685,502,18,amber,"终局首领   /   塔露拉",true);
            c.Text(520,529,38,white,name.c_str(),true,675);
            c.Line(522,589,1212,589,rule);
            c.Stat(522,606,"敌人",game.Level().TotalEnemyCount());
            c.Stat(628,606,"波次",game.TotalWaves());
            c.Stat(734,606,"初始费用",game.Cost());
            c.Stat(854,606,"基地生命",game.MaxBaseHealth());
            if (c.Button(975,610,237,"进入战场",false,true) || enter) request = {Action::Start};
        }
        if (c.Hover(64,630,216,52) && ImGui::IsMouseClicked(0)) request = {Action::Home};
        c.Text(68,642,19,white,"<   返回主菜单    Esc",true);
        if (back) request = {Action::Home};
        return request;
    }


    struct Item { const char* label; Action action; };
    Item items[5]{};
    int n = 0;
    float y = 345.f;
    if (m_page == Page::Home) {
        c.Rect(70,123,47,4,cyan);
        c.Text(65,135,86,white,"立体塔防",true);
        c.Text(72,241,17,cyan,"T O W E R    D E F E N S E",true);
        y = 291.f;
        items[n++] = {"开始游戏",Action::Stages};
        items[n++] = {"作战图鉴",Action::Guide};
        items[n++] = {"游戏设置",Action::Settings};
        items[n++] = {"关卡编辑器",Action::Editor};
        items[n++] = {"退出游戏",Action::Quit};
        c.Rect(947,627,3,41,cyan);
        c.Text(966,621,16,muted,location);
        c.Text(966,642,22,white,name.c_str(),true,242);
    } else {
        const bool pause = m_page == Page::Pause;
        const bool win = game.GetPhase() == Game::Phase::Victory;
        const auto accent = (pause || win) ? cyan : amber;
        c.Rect(70,115,26,18,accent);
        if (pause) {
            c.Rect(78,119,3,10,dark);
            c.Rect(85,119,3,10,dark);
        } else if (win) {
            c.Line(76,123,81,128,dark,2);
            c.Line(81,128,90,119,dark,2);
        } else {
            c.Line(78,119,88,129,dark,2);
            c.Line(78,129,88,119,dark,2);
        }
        c.Text(105,113,17,accent,pause ? "PAUSED" : win ? "VICTORY" : "DEFEAT",true);
        c.Text(64,137,60,white,pause ? "战斗暂停" : win ? "战斗胜利" : "防线失守",true);
        c.Text(70,224,23,accent,name.c_str(),true,480);
        c.Line(70,273,534,273,rule);
        c.Stat(70,289,"击杀",game.Kills());
        c.Stat(174,289,"基地生命",game.BaseHealth());
        c.Stat(300,289,"波次",game.WaveNumber());
        const int seconds = static_cast<int>(game.WaveClock());
        char clock[32];
        std::snprintf(clock,sizeof(clock),"%02d:%02d",seconds/60,seconds%60);
        c.Text(402,289,16,muted,"战斗用时");
        c.Text(402,311,32,white,clock,true);
        y = 371.f;
        if (pause) {
            items[n++] = {"继续游戏",Action::Resume};
            items[n++] = {"游戏设置",Action::Settings};
        }
        if (playtest) items[n++] = {"返回编辑器",Action::Editor};
        else if (win && active && active->readOnly) {
            const auto next = NextBuiltinLevel(levels,active->key);
            if (next && levels[*next].builtinNumber > active->builtinNumber)
                items[n++] = {"下一关",Action::Next};
        }
        items[n++] = {"重新挑战",Action::Retry};
        if (!playtest) {
            if (!pause) items[n++] = {"选择关卡",Action::Stages};
            items[n++] = {pause ? "放弃战斗并返回主菜单" : "返回主菜单",Action::Home};
        }
        if (Press(ImGuiKey_R)) request = {Action::Retry};
        if (back) request = {pause ? Action::Resume : playtest ? Action::Editor : Action::Stages};
    }
    m_focus = (m_focus + (down ? 1 : up ? -1 : 0) + n) % n;
    for (int i=0; i<n; ++i) {
        if (c.Button(70,y+float(i)*69.f,354,items[i].label,i==m_focus,i==m_focus) || (enter && i==m_focus))
            request = {items[i].action};
    }
    c.Text(70,658,16,muted,"W / S   选择       Enter   确认");
    const auto audioSwitch = [&](float x, const char* label, bool on, Action action) {
        const bool hover = c.Hover(x,648,146,36);
        c.Rect(x,648,146,36,hover ? IM_COL32(37,82,103,242) : IM_COL32(22,39,54,225));
        c.Text(x+12,657,16,white,label);
        c.Text(x+110,657,16,on ? cyan : muted,on ? "开" : "关",true);
        if (hover && ImGui::IsMouseClicked(0)) request = {action};
    };
    audioSwitch(355,"F6   配乐",music,Action::Music);
    audioSwitch(774,"F7   音效",effects,Action::Effects);

    constexpr float left = 521.f, width = 170.f;
    const bool hoverVolume = c.Hover(left-10,648,width+20,36);
    if (ImGui::IsMouseClicked(0)) m_draggingVolume = hoverVolume;
    if (!ImGui::IsMouseDown(0)) m_draggingVolume = false;
    if (m_draggingVolume && c.scale > 0.f) {
        const float ratio = (ImGui::GetMousePos().x - c.P(left,666).x) / (width*c.scale);
        musicPercent = static_cast<int>(std::round(std::clamp(ratio,0.f,1.f)*100.f));
        request.musicPercent = musicPercent;
    }
    c.Rect(501,648,261,36,IM_COL32(22,39,54,225));
    const float knob = left + width * static_cast<float>(musicPercent) / 100.f;
    c.Line(left,666,left+width,666,rule,4);
    c.Line(left,666,knob,666,music ? cyan : muted,4);
    c.draw->AddCircleFilled(c.P(knob,666),(hoverVolume || m_draggingVolume ? 8.f : 6.f)*c.scale,white);
    char percent[8];
    std::snprintf(percent,sizeof(percent),"%d%%",musicPercent);
    c.Text(706,657,16,music ? white : muted,percent,true);
    return request;
}
