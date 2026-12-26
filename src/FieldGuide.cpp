#include "FieldGuide.h"
#include "BattleHud.h"
#include "GuidePreview.h"
#include "BossChallenge.h"
#include "Camera.h"
#include "TowerRange.h"
#include "OperatorBalance.h"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <utility>
#include <vector>

namespace {
constexpr ImU32 white = IM_COL32(242,249,255,255);
constexpr ImU32 muted = IM_COL32(160,187,204,255);
constexpr ImU32 cyan = IM_COL32(79,224,248,255);
constexpr ImU32 amber = IM_COL32(255,170,87,255);
constexpr ImU32 panel = IM_COL32(15,32,47,233);
constexpr ImU32 line = IM_COL32(158,198,218,60);
constexpr ImU32 ink = IM_COL32(5,18,30,255);

struct OperatorEntry {
    const char* name;
    const char* role;
    const char* skill;
    const char* description;
};
constexpr std::array<OperatorEntry,static_cast<std::size_t>(td::TowerClass::Count)> operators{{
    {"狙击","高台  /  物理对空","超载强袭","精准优先对空，扇射最多 3 个目标。\n贯穿沿直线攻击，伤害提高 1。"},
    {"术士","高台  /  法术对空","双束协鸣","浮游猫协同施法。分散清杂，\n集火对付高防御目标。"},
    {"近卫","地面与围栏  /  爆发","拔刀解放","剑意达 40% 后可拔刀。\n蓄势时不攻击，解放后横扫前方。"},
    {"重装","地面与围栏  /  防护","禾田护盾","禾田向周围扩散。开启护盾，\n同时治疗周围九格内的友方。"},
    {"先锋","地面与围栏  /  费用","铁骑冲锋","沿道路召来四骑。击杀返费，\n加快全队再部署。"},
    {"医疗","高台  /  治疗","翠幕庇护","治疗前后区域内的友方。\n在敌方爆发前展开翠幕。"},
    {"辅助","高台  /  控制","凛冬脉冲","禁律减速，浮律标记敌人。\n全图释放两次冰冻脉冲。"},
    {"特种","地面、围栏与高台  /  位移","强力推拉","切换推离与牵引，将轻敌送入坑洞。\n技能影响周围九格。"}
}};

// Alternate forms share one preview. Editor templates remain available in F3.
struct EnemyGuide {
    std::vector<EnemyTemplate> cards;
    EnemyTemplate flying;

    EnemyGuide() {
        for (auto& enemy : DefaultEnemyTemplates()) {
            if (enemy.isFlying) flying = std::move(enemy);
            else cards.push_back(std::move(enemy));
        }
        cards.push_back(MakeChallengeBoss());
    }
};

const EnemyGuide& Enemies() {
    static const EnemyGuide guide;
    return guide;
}

// Measure the normal hit-to-hit interval with the actual 60 Hz combat state
// machine. The cooldown alone excludes the animation. Guard attacks while drawn.
float AttackPeriod(td::TowerClass cls) {
    static const auto periods = [] {
        std::array<float, operators.size()> values{};
        for (std::size_t i = 0; i < values.size(); ++i) {
            td::TowerCombatState state{};
            state.cls = static_cast<td::TowerClass>(i);
            if (state.cls == td::TowerClass::Guard) {
                state.skillActive = true;
                state.stateTimerSec = td::kTowerSpecs[i].skillDurationSec;
            }
            int firstHit = -1;
            for (int tick = 0; tick < 600; ++tick) {
                if (!td::StepTower(state, 1.f/60.f, true, false).attackTriggered) continue;
                if (firstHit >= 0) {
                    values[i] = static_cast<float>(tick-firstHit)/60.f;
                    break;
                }
                firstHit = tick;
            }
        }
        return values;
    }();
    return periods[static_cast<std::size_t>(cls)];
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
    const auto& card = Enemies().cards[static_cast<std::size_t>(m_enemy)];
    return card.tier == EnemyTier::Boss ? -2 : -3-static_cast<int>(card.visualVariant);
}

bool FieldGuide::Draw(GuidePreview& preview, const SceneRenderer& scene, float time) {
    const Canvas c;
    const auto& roster = Enemies().cards;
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
    for (int i=0;i<count;++i) {
        const auto n = static_cast<std::size_t>(i);
        const auto* label = m_enemies ? roster[n].name.c_str() :
            operators[static_cast<std::size_t>(kHudClassOrder[n])].name;
        char item[96];
        std::snprintf(item,sizeof(item),"%02d      %s",i+1,label);
        if (c.Button(56,146.f+static_cast<float>(i)*54.f,333,48,item,i==index,accent))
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
        const auto stats = td::StatsFor(cls, td::OperatorProfile::Battle);
        c.Text(866,148,18,accent,"干员档案");
        c.Stat(866,190,"部署费用",stats.deployCost);
        c.Stat(995,190,"生命",stats.maxHealth);
        if (cls == td::TowerClass::Medic) c.Stat(1124,190,"治疗",stats.heal);
        else if (cls == td::TowerClass::Specialist) c.Stat(1124,190,"撞墙伤害",1);
        else c.Stat(1124,190,cls == td::TowerClass::Guard ? "拔刀攻击" : "攻击",stats.attack);
        std::snprintf(info,sizeof(info),"地面阻挡  %d / %d（常态 / 技能）",spec.groundBlock,spec.skillGroundBlock);
        c.Text(866,260,17,muted,info);
        std::snprintf(info,sizeof(info),"出手周期  %.2f 秒     首次技能  %d 秒",
                      static_cast<double>(AttackPeriod(cls)),cls == td::TowerClass::Guard ? 8 : 20);
        c.Text(866,288,17,muted,info);
        c.Rect(866,324,358,1,line);
        c.Text(866,344,25,white,entry.skill);
        c.Text(866,385,18,muted,entry.description,358);
        DrawRange(c,cls);
    } else {
        const auto& card = roster[static_cast<std::size_t>(index)];
        const bool boss = card.tier == EnemyTier::Boss;
        const bool forms = !boss && card.visualVariant == Enemies().flying.visualVariant;
        if (forms) {
            if (c.Button(866,144,120,38,"地面",!m_flying,amber)) m_flying = false;
            if (c.Button(994,144,120,38,"飞行",m_flying,amber)) m_flying = true;
        } else if (boss) {
            constexpr const char* names[] = {"烬印","十字焚线","余火"};
            for (int i=0;i<3;++i)
                if (c.Button(866.f+static_cast<float>(i)*121.f,144,115,38,names[i],m_bossStage==i,amber))
                    m_bossStage = i;
        } else {
            c.Text(866,151,18,accent,"敌人档案");
        }
        const auto& e = forms && m_flying ? Enemies().flying : card;
        const auto& stage = BossState::stages[m_bossStage];
        c.Text(450,536,31,white,e.name.c_str());
        c.Text(450,583,18,accent,boss ? "首领  /  第五关  JT8-3" :
            e.isFlying ? "飞行  /  无法阻挡" : "地面  /  可阻挡");
        c.Stat(866,202,"生命",e.maxHp);
        c.Stat(995,202,"攻击",boss ? stage.attack : e.attackDamage);
        c.Stat(1124,202,"防御",e.defense);
        c.Stat(866,279,"法抗 (%)",e.artsResist);
        c.Stat(995,279,"重量",e.baseWeight);
        c.Text(1124,279,16,muted,"移速 (格/秒)");
        std::snprintf(info,sizeof(info),"%.2f",static_cast<double>(boss ? stage.speed : e.moveSpeed));
        c.Text(1124,304,26,white,info);
        c.Text(866,358,18,amber,"蓝门共用 1 点生命，漏怪即败");
        c.Rect(866,396,358,1,line);
        if (boss) {
            constexpr const char* thresholds[] = {"出场时","生命降至 56 或出场 12 秒","生命降至 28 或出场 24 秒"};
            constexpr const char* effects[] = {
                "锁定最后部署的格子，造成 2 点伤害。",
                "对锁定格整行、整列造成 3 点伤害。",
                "十字与四角受到 3 点伤害，附加灼烧。"};
            c.Text(866,418,20,white,thresholds[m_bossStage]);
            c.Text(866,454,18,muted,effects[m_bossStage],354);
            c.Text(866,517,17,amber,"从左上红门出场，进传送门前停留 3 秒。\n留意 2.5 秒预警，及时撤出被锁定的格子。",356);
        } else {
            const char* hint = e.isFlying ? "第三关首波就会出现。让狙击面向空路，切到扇射可同时处理多个目标。" :
                e.visualVariant == EnemyVisualVariant::FurMonster ? "生命高，免疫坑洞。用重装拦住，让后排持续攻击。" :
                e.visualVariant == EnemyVisualVariant::Lamb ? "移速快，进入射程后很快就会穿过。提前部署先锋或沿道路方向射击。" :
                "普通红怪可以被先锋一击消灭。空降时留意落点，落地后再拦截。";
            c.Text(866,418,20,white,"应对方式");
            c.Text(866,454,19,muted,hint,350);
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
