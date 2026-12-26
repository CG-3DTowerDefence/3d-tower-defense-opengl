#include "FieldGuide.h"
#include "BattleHud.h"
#include "GuidePreview.h"
#include "BossChallenge.h"
#include "Camera.h"
#include "TowerRange.h"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {
constexpr ImU32 white = IM_COL32(242,249,255,255);
constexpr ImU32 muted = IM_COL32(160,187,204,255);
constexpr ImU32 cyan = IM_COL32(79,224,248,255);
constexpr ImU32 amber = IM_COL32(255,170,87,255);
constexpr ImU32 panel = IM_COL32(15,32,47,233);
constexpr ImU32 line = IM_COL32(158,198,218,60);
constexpr ImU32 ink = IM_COL32(5,18,30,255);
constexpr int pageSize = 8;

struct OperatorEntry {
    const char* name;
    const char* role;
    const char* skill;
    const char* description;
};
constexpr std::array<OperatorEntry,static_cast<std::size_t>(td::TowerClass::Count)> operators{{
    {"狙击","高台  /  物理对空","超载强袭","切换精准、扇射或贯穿。\n开技能前先选定射击模式。"},
    {"术士","高台  /  法术对空","双束协鸣","浮游猫协同施法。分散清杂，\n集火对付高防御目标。"},
    {"近卫","地面与围栏  /  爆发","拔刀解放","剑意达 40% 后可拔刀。\n蓄势时不攻击，解放后横扫前方。"},
    {"重装","地面与围栏  /  防护","禾田护盾","禾田向周围扩散。开启护盾，\n同时治疗周围九格内的友方。"},
    {"先锋","地面与围栏  /  费用","铁骑冲锋","沿道路召来四骑。击杀返费，\n加快全队再部署。"},
    {"医疗","高台  /  治疗","翠幕庇护","治疗前后区域内的友方。\n在敌方爆发前展开翠幕。"},
    {"辅助","高台  /  控制","凛冬脉冲","禁律与浮律分别干扰能力和重量。\n全图释放两次冰冻脉冲。"},
    {"特种","地面、围栏与高台  /  位移","强力推拉","切换推离与牵引，将轻敌送入坑洞。\n技能影响周围九格。"}
}};

struct Intel { const char* ability; const char* counter; };
// Keep catalog order identical to EnemyTemplateId. Stats are always read from
// the actual templates, including all three independent totem variants.
constexpr Intel intel[] = {
    {"基础近战","在道路交汇处阻挡，给后排留出射击时间。"},
    {"轻装疾行","短距离冲刺快。用先锋截住，或从侧面推入坑洞。"},
    {"重甲推进","物理防御高。让术士覆盖它被阻挡的位置。"},
    {"远程点射","靠近前就能射击。让能承伤的干员最后落地。"},
    {"空中穿越","无视地面阻挡。把狙击和术士朝向飞行路线。"},
    {"空降突袭","注意落点，在后排附近预留阻挡位置。"},
    {"阵亡分裂","阵亡时出现多个子体。用禁律压制或准备扇射。"},
    {"自爆与灼烧","远距离击杀，避免爆炸同时命中多名干员。"},
    {"持续失血","每秒损失生命。用控制拖延它的推进。"},
    {"重矛投掷","远程单次伤害高。利用攻击间隔治疗或撤退。"},
    {"隐匿伏击","阻挡后现身。用重装承受第一次强化攻击。"},
    {"蓄力处刑","蓄力时施加沉默打断，或撤离被锁定的目标。"},
    {"折射护盾","护盾提供额外法抗。先用物理攻击或沉默破盾。"},
    {"破障横扫","会击碎障碍并波及相邻十字格。分散地面干员。"},
    {"过载加速","受击后预热，随后移速和攻速提高。集中火力。"},
    {"按次数承伤","生命按受击次数扣减，优先采用高频攻击。"},
    {"搭载运输","无法阻挡。卸载前提前布置好拦截线。"},
    {"疾行光环","同伴移速提高。提早阻挡并优先击破图腾。"},
    {"隐匿光环","附近同伴隐身。安排地面阻挡使它们显形。"},
    {"偏折光环","远距离攻击受削弱。靠近目标后再集火。"}
};
static_assert(std::size(intel) == static_cast<std::size_t>(EnemyTemplateId::Count));
constexpr Intel campaignIntel[] = {
    {"烬印  /  十字焚线  /  余火","锁定最后部署的格子。二阶段焚烧整行整列，三阶段波及四角并附加灼烧。"},
    {"正面接敌","生命较低。安排先锋拦截，尽早积累部署费用。"},
    {"重型单位","难以位移，抵达终点会扣除两点基地生命。"},
    {"快速穿线","移速快。用地面干员拦截或沿直线提前射击。"},
    {"低空突进","无法用地面阻挡，使用能够对空的远程干员。"}
};

const std::vector<EnemyTemplate>& Enemies() {
    static const auto roster = [] {
        auto entries = DefaultEnemyTemplates();
        entries.insert(entries.begin(),MakeChallengeBoss());
        for (const auto& spec : EnemyTemplateCatalog()) entries.push_back(MakeEnemyTemplate(spec.id));
        return entries;
    }();
    return roster;
}

struct Canvas {
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    ImVec2 size = ImGui::GetIO().DisplaySize;
    float scale = std::min(size.x/1280.f,size.y/720.f);
    ImVec2 P(float x, float y) const {
        return {size.x*.5f+(x-640.f)*scale,size.y*.5f+(y-360.f)*scale};
    }
    void Rect(float x,float y,float w,float h,ImU32 color) const {
        draw->AddRectFilled(P(x,y),P(x+w,y+h),color);
    }
    void Text(float x,float y,float px,ImU32 color,const char* label,float wrap = 0.f) const {
        draw->AddText(ImGui::GetFont(),px*scale,P(x,y),color,label,nullptr,wrap*scale);
    }
    bool Button(float x,float y,float w,float h,const char* label,bool active,ImU32 accent) const {
        const bool hover = ImGui::IsMouseHoveringRect(P(x,y),P(x+w,y+h),false);
        if (hover) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        Rect(x,y,w,h,active ? accent : hover ? IM_COL32(38,72,92,255) : panel);
        Text(x+16,y+(h-19.f)*.5f,19,active ? ink : white,label);
        return hover && ImGui::IsMouseClicked(0);
    }
    void Stat(float x,float y,const char* title,int amount) const {
        char n[20];
        std::snprintf(n,sizeof(n),"%d",amount);
        Text(x,y,16,muted,title);
        Text(x,y+25,26,white,n);
    }
};

void DrawRange(const Canvas& c,td::TowerClass cls) {
    const auto range = td::GetTowerRangeSpec(cls,td::TowerMode::Default);
    c.Text(866,467,17,muted,cls == td::TowerClass::Guard ? "解放范围  /  朝上" : "默认范围  /  朝上");
    for (int row = 0; row < 6; ++row) {
        for (int col = 0; col < 5; ++col) {
            const int forward = 3-row, right = col-2;
            bool inside = false;
            for (std::size_t i = 0; i < range.count; ++i)
                if (range.offsets[i].forward == forward && range.offsets[i].right == right) inside = true;
            const float x = 866.f+static_cast<float>(col)*19.f;
            const float y = 502.f+static_cast<float>(row)*19.f;
            c.Rect(x,y,16,16,inside ? cyan : line);
            if (!forward && !right) c.Rect(x,y,16,16,amber);
        }
    }
    c.Rect(993,533,11,11,amber);
    c.Text(1015,529,17,white,"部署格");
    c.Rect(993,567,11,11,cyan);
    c.Text(1015,563,17,white,"覆盖区域");
}
} // namespace

int FieldGuide::SelectedClass() const {
    if (!m_enemies) return static_cast<int>(kHudClassOrder[static_cast<std::size_t>(m_operator)]);
    if (!m_enemy) return -2;
    return -3-static_cast<int>(Enemies()[static_cast<std::size_t>(m_enemy)].visualVariant);
}

bool FieldGuide::Draw(GuidePreview& preview, const SceneRenderer& scene, float time) {
    const Canvas c;
    const auto& roster = Enemies();
    const int previous = m_enemies ? -m_enemy-1 : m_operator;
    c.draw->AddRectFilled({0,0},c.size,IM_COL32(4,14,24,238));
    c.Text(56,43,36,white,"作战图鉴");
    if (c.Button(438,40,171,48,"干员图鉴",!m_enemies,cyan)) m_enemies = false;
    if (c.Button(617,40,171,48,"敌人图鉴",m_enemies,amber)) m_enemies = true;
    if (ImGui::IsKeyPressed(ImGuiKey_Tab,false)) m_enemies = !m_enemies;
    if (c.Button(1078,40,146,48,"返回  ESC",false,white) ||
        ImGui::IsKeyPressed(ImGuiKey_Escape,false) || ImGui::IsMouseClicked(1)) return true;
    const ImU32 accent = m_enemies ? amber : cyan;
    c.Rect(56,112,1168,1,line);
    int& index = m_enemies ? m_enemy : m_operator;
    const int count = m_enemies ? static_cast<int>(roster.size()) : static_cast<int>(operators.size());
    const bool overModel = ImGui::IsMouseHoveringRect(c.P(420,146),c.P(844,521),false);
    const float wheel = overModel ? 0.f : ImGui::GetIO().MouseWheel;
    if (wheel < 0 || ImGui::IsKeyPressed(ImGuiKey_DownArrow) || ImGui::IsKeyPressed(ImGuiKey_S))
        index = (index+1)%count;
    if (wheel > 0 || ImGui::IsKeyPressed(ImGuiKey_UpArrow) || ImGui::IsKeyPressed(ImGuiKey_W))
        index = (index+count-1)%count;
    const int pages = (count+pageSize-1)/pageSize;
    if (pages > 1) {
        if (c.Button(56,590,112,42,"上一页",false,accent) || ImGui::IsKeyPressed(ImGuiKey_LeftArrow))
            index = ((index/pageSize+pages-1)%pages)*pageSize;
        if (c.Button(277,590,112,42,"下一页",false,accent) || ImGui::IsKeyPressed(ImGuiKey_RightArrow))
            index = ((index/pageSize+1)%pages)*pageSize;
        char page[24];
        std::snprintf(page,sizeof(page),"%d / %d",index/pageSize+1,pages);
        c.Text(196,600,19,muted,page);
    }
    const int first = index/pageSize*pageSize;
    for (int i=first;i<std::min(count,first+pageSize);++i) {
        const auto n = static_cast<std::size_t>(i);
        const auto* label = m_enemies ? roster[n].name.c_str() :
            operators[static_cast<std::size_t>(kHudClassOrder[n])].name;
        char item[96];
        std::snprintf(item,sizeof(item),"%02d      %s",i+1,label);
        if (c.Button(56,146.f+static_cast<float>(i-first)*54.f,333,48,item,i==index,accent))
            index = i;
    }

    if (previous != (m_enemies ? -index-1 : index)) {
        m_angle = 0.f;
        m_zoom = 1.f;
    }
    if (ImGui::IsMouseClicked(0)) m_dragging = overModel;
    if (!ImGui::IsMouseDown(0)) m_dragging = false;
    if (m_dragging || overModel) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    if (m_dragging && c.scale > 0.f) m_angle += ImGui::GetIO().MouseDelta.x * .013f / c.scale;
    if (overModel) {
        m_zoom = std::clamp(m_zoom + ImGui::GetIO().MouseWheel*.10f,.6f,1.9f);
        if (ImGui::IsMouseDoubleClicked(0)) { m_zoom = 1.f; m_angle = 0.f; }
    }
    const auto previewTexture = preview.Draw(scene,SelectedClass(),time,m_angle,m_zoom);
    c.Rect(420,146,424,486,panel);
    c.Rect(420,146,424,2,accent);
    if (previewTexture) {
        c.draw->AddImage(static_cast<ImTextureID>(previewTexture),c.P(450,155),c.P(814,519),{0,1},{1,0});
    } else {
        const auto center = c.P(632,337);
        for (int i=1;i<=3;++i) c.draw->AddCircle(center,39.f*static_cast<float>(i)*c.scale,line,64,2*c.scale);
        c.draw->AddNgon(center,85.f*c.scale,accent,6,3.f*c.scale);
        c.Text(597,318,36,accent,m_enemies ? "敌方" : "干员");
    }
    char info[128];
    if (!m_enemies) {
        const auto cls = kHudClassOrder[static_cast<std::size_t>(index)];
        const auto n = static_cast<std::size_t>(cls);
        const auto& entry = operators[n];
        const auto& spec = td::kTowerSpecs[n];
        c.Text(450,536,31,white,entry.name);
        c.Text(450,583,18,accent,entry.role);
        c.Text(866,148,18,accent,"干员档案");
        c.Stat(866,198,"部署费用",spec.deployCost);
        c.Stat(995,198,"常态阻挡",spec.groundBlock);
        c.Stat(1124,198,"技能阻挡",spec.skillGroundBlock);
        std::snprintf(info,sizeof(info),"基础间隔  %.2f 秒",static_cast<double>(spec.attackIntervalSec));
        c.Text(866,271,18,muted,info);
        c.Rect(866,309,358,1,line);
        c.Text(866,329,25,white,entry.skill);
        c.Text(866,375,19,muted,entry.description,358);
        DrawRange(c,cls);
    } else {
        const auto n = static_cast<std::size_t>(index);
        const auto& e = roster[n];
        const auto& note = e.baseTemplateId ? intel[static_cast<std::size_t>(*e.baseTemplateId)] : campaignIntel[n];
        c.Text(450,536,31,white,e.name.c_str());
        c.Text(450,583,18,accent,index == 0 ? "首领  /  第五关  JT8-3" :
            e.tier == EnemyTier::Elite ? "精英  /  敌人模板" : e.baseTemplateId ? "常规  /  敌人模板" : "常规  /  战役");
        c.Text(866,148,18,accent,"基础档案");
        c.Stat(866,198,"生命",e.maxHp);
        c.Stat(995,198,"攻击",e.attackDamage);
        c.Stat(1124,198,"防御",e.defense);
        c.Stat(866,275,"法抗 (%)",e.artsResist);
        c.Stat(995,275,"重量",e.baseWeight);
        c.Stat(1124,275,"入侵损失",e.goalDamage);
        std::snprintf(info,sizeof(info),"%s   /   基础移速  %.2f",e.isFlying ? "空中" : "地面",static_cast<double>(e.moveSpeed));
        c.Text(866,350,18,muted,info);
        c.Rect(866,391,358,1,line);
        c.Text(866,411,20,white,note.ability);
        c.Text(866,449,19,muted,note.counter,350);
        if (index == 0) {
            c.Text(866,547,17,amber,"生命降至 2/3、1/3 或经过 12、24 秒\n时转阶段。部署诱饵后撤出预警格。\n每次进传送门前停留 3 秒，趁机集火。");
        }
    }
    c.Rect(56,654,1168,1,line);
    c.Text(56,674,16,muted,"Tab   切换图鉴         W / S   选择档案         拖动旋转模型         滚轮缩放         双击复位         右键返回");
    return false;
}

void DrawBossHud(const Game& game, const Camera& camera, int width, int height) {
    const auto& cast = game.Boss();
    if (cast.phase == 0 || width <= 0 || height <= 0) return;
    const auto it = std::find_if(game.Enemies().begin(),game.Enemies().end(),
        [&](const Game::Enemy& e) { return game.IsBoss(e) && e.health > 0; });
    if (it == game.Enemies().end()) return;

    Canvas c;
    c.draw = ImGui::GetBackgroundDrawList();
    constexpr ImU32 fire = IM_COL32(255,95,54,255);
    if (cast.warning > 0) {
        const auto vp = camera.Projection()*camera.View();
        const auto& grid = game.Grid();
        const float half = grid.TileHalfWidth();
        const float pulse = 0.5f+0.5f*std::sin(10.f*game.SimTime());
        const int alpha = 48+static_cast<int>(65.f*pulse);
        for (int z=0; z<grid.CellsZ(); ++z) {
            for (int x=0; x<grid.CellsX(); ++x) {
                const TileCoord cell{x,z};
                if (!cast.Threatens(cell) || grid.At(cell).kind == TileKind::Void) continue;
                const auto center = grid.CellCenter(cell);
                constexpr glm::vec2 corners[] = {{-1,-1},{1,-1},{1,1},{-1,1}};
                ImVec2 points[4];
                bool visible = true;
                for (int n=0; n<4; ++n) {
                    const auto p = vp*glm::vec4(center.x+corners[n].x*half,center.y+0.03f,
                                               center.z+corners[n].y*half,1.f);
                    if (p.w <= 0.01f) { visible = false; break; }
                    points[n] = {(1.f+p.x/p.w)*0.5f*static_cast<float>(width),
                                 (1.f-p.y/p.w)*0.5f*static_cast<float>(height)};
                }
                if (!visible) continue;
                const bool locked = cell == cast.target;
                c.draw->AddConvexPolyFilled(points,4,IM_COL32(255,54,8,locked ? alpha+54 : alpha));
                c.draw->AddPolyline(points,4,locked ? white : fire,ImDrawFlags_Closed,2.f*c.scale);
                if (locked) {
                    c.draw->AddLine(points[0],points[2],white,2.f*c.scale);
                    c.draw->AddLine(points[1],points[3],white,2.f*c.scale);
                }
            }
        }
    }
    const char* name = cast.phase == 1 ? "烬印" : cast.phase == 2 ? "十字焚线" : "余火";
    char label[96];
    std::snprintf(label,sizeof(label),"塔露拉    %d / 3      %d / %d",cast.phase,it->health,it->MaxHealth());
    c.Rect(871,12,392,68,IM_COL32(13,19,27,235));
    c.Rect(871,12,4,68,fire);
    c.Text(886,21,18,white,label);
    if (cast.warning > 0) {
        std::snprintf(label,sizeof(label),"%s  %.1f 秒",name,static_cast<double>(cast.warning));
        c.Text(1115,21,17,amber,label);
    } else c.Text(1115,21,17,muted,name);
    c.Rect(886,51,360,9,line);
    c.Rect(886,51,360.f*static_cast<float>(it->health)/static_cast<float>(it->MaxHealth()),9,fire);
    for (float x : {1006.f,1126.f}) c.Rect(x,51,2,9,ink);
    if (cast.warning > 0) c.Rect(886,66,360.f*(1.f-cast.warning/BossState::kCastSeconds),4,amber);
}
