#include "RenderDebugPanel.h"
#include "HiZPyramid.h"
#include "PbrRenderer.h"
#include "PortalRenderer.h"
#include "SpotShadowAtlas.h"
#include "UiTheme.h"

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <stdexcept>
#include <string>

namespace {

constexpr float kBakedFontPx = 22.0F;
constexpr float kUiScalePresets[]{0.90F, 1.00F, 1.15F, 1.30F};
constexpr const char* kUiScaleLabels[]{"90%", "100%", "115%", "130%"};

void LoadDebugFont(ImGuiIO& io) {
    ImFontConfig config;
    config.Flags |= ImFontFlags_NoLoadError;
    config.OversampleH = 2;
    config.OversampleV = 2;
    config.PixelSnapH = true;
    static ImVector<ImWchar> glyphRanges;
    glyphRanges.clear();
    ImFontGlyphRangesBuilder builder;
    builder.AddRanges(io.Fonts->GetGlyphRangesChineseSimplifiedCommon());
    builder.AddText("作弊台");
    builder.AddText("摄影对比切换视图还原硬阴影软全局光照浅水模拟体积雾传送门旋涡透视屏幕空间反射抗锯齿景深几何提交逐物间接绘制瓦片热力流速湿润");
    builder.AddText("√×★—·…“”‘’【】（）《》");
    // F3 template controls and registry names include less common CJK glyphs.
    builder.AddText("·不与个为义亡人从份伤位体例修倍偏允先光免入关兵兽写决冷减击分刑删制刺副力加动匿十半单卡卫却原只可名命四围图地坑型基增士处复外多大套子字定客害容射小巡差度建引径御徽怪成战手扣抗折护指挡损掷搭改攻放效数斗新无时普晶最未本术机板果染标框模次步死殊母每比毛法波深溅炸点烧热燃爆特狂狙率环生用由甲界疫疾白盾矛破础离秒称移程空突章签类粉精索红级组缩羊群者能腾自至航色节英范蓄血行被袭裂装观角认许请读越距踪身车载边过运近进远通速重量锤长间防阻降限除隐隔障集预飞首高黄默（），");
    builder.AddText("·…≤、一上下不与丢中为于人仅件份传位余作保修值停先光入关冲冻出击删判到制前剩力动区占卡即卸原发取可台右后听命器围图在地场坏基增备复外大失始存定容导少工巨已底延开强当形径必态恢成或截拦择指按损据推搭摧操擦改攻放效敌数整文新无旧时是有未板果查柱标格检模橙橡次正步毁泉法波活消涌清激点物玩生用界留的皮监目石破碍示秒移稿空突第箱簇组终缩缺置群联能自范草菇菌落行表被要览触计认设试该请调负败起超越路载运进连迟退送选通重量钟键门闭阈阻降除障需非面须预高默（），："); // F3-B
    builder.AddText("·×–→、。三上下不与业东两个中亮伏休伤伴位侧保倍倒停先光入全八六共具再军冬冰冲冷冻准减凛击刀刃分切利别制刻削前剑力加助势北匹医十千半协南卡卫却压友双发取可台右合同名后向周命唤四围图地坑块坚坠塔境士备外太央失头始字守定害对射小尖就居展左已幕并庇序底度延开引张弧弱强当形律御徽心快态悬情意愿或战扇手扫技折护抵拉拔拖拽持按挡换捷排控推提撤操攻放效敌散整文斗斜斩新方时星晰晶暂暗朝期术杀束杠条板标栏核格框横段气水治沿法波浮浸消涨清游源满潮火点牌牵特状狙猫环瓣生用田疗盘盾矛矢石砖硬祈禁离禾种移程空穿突章签简箭箱粗精红线结继绪续缩罩置署群翠职胜能脉脊色芒范获菱落蓄蔓蛰血行表袭装西角解触计认识详贯贴费赏超足路轨轻载辅边近返进述退选速道遮部释重量金钮铁锋键长间队防阶阻限随隔集零面顶题额骑骨高鸣默齐（），：；"); // Phase 2C BattleHud
    builder.BuildRanges(&glyphRanges);
    ImFont* loaded = nullptr;
    for (const char* path : {"C:/Windows/Fonts/msyh.ttc", "C:/Windows/Fonts/msyh.ttf",
                            "C:/Windows/Fonts/simhei.ttf", "C:/Windows/Fonts/Deng.ttf"}) {
        if (ImFont* font = io.Fonts->AddFontFromFileTTF(path, kBakedFontPx, &config, glyphRanges.Data)) {
            loaded = font;
            break;
        }
    }
    if (loaded) {
        static constexpr ImWchar kSymbolRanges[]{0x25A0, 0x25FF, 0};
        ImFontConfig mergeCfg = config;
        mergeCfg.MergeMode = true;
        mergeCfg.GlyphOffset = {0.0F, 0.5F};
        io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/seguisym.ttf", kBakedFontPx * 0.90F, &mergeCfg, kSymbolRanges);
        io.FontDefault = loaded;
        return;
    }
    config.SizePixels = kBakedFontPx;
    io.FontDefault = io.Fonts->AddFontDefault(&config);
}

const char* CsvPathLabel(RenderPath path, DeferredMode mode) {
    switch (path) {
        case RenderPath::DeferredPbr:
            return mode == DeferredMode::Tiled ? "Deferred Tiled (4B)" : "Deferred Fullscreen (4A)";
        default: return "Legacy";
    }
}

const char* DisplayPathLabel(RenderPath path, DeferredMode mode) {
    switch (path) {
        case RenderPath::DeferredPbr:
            return mode == DeferredMode::Tiled ? "瓦片延迟渲染" : "全屏延迟渲染";
        default: return "传统基线 (Legacy)";
    }
}

void CopyGpuCsvToClipboard(const GpuTimer& timer) {
    const auto& sample = timer.Latest();
    if (!sample) {
        return;
    }
    const auto* rendererStr = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    char csv[1536];
    std::snprintf(csv, sizeof(csv),
                  "GPU,Path,Lights,Shadow,SpotShadow,Opaque or Geometry,HiZBuildPass,Tile Cull,SSAO,Deferred Light,SsssPass,Skybox,SSR,Fluid Sim,Water,Transparent,Particle Compute,Particle Draw,Volumetric,Bokeh DoF,Bloom,Present,FXAA,Overlay/HUD,Total GPU,SSGI,TAA,MotionBlur,AutoExposure,DecalPass,AtmospherePass,GpuCullPass,VxgiInjectPass,VxgiTracePass,CloudPass,CloudShadowPass,LtcAreaLights,VfxComputePass,WboitPass,PortalPass\n"
                  "\"%s\",%s,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%d,%.3f,%.3f,%.3f",
                  rendererStr ? rendererStr : "Unknown",
                  CsvPathLabel(sample->path, sample->deferredMode), sample->lightCount, sample->shadow,
                  sample->spotShadow, sample->opaque, sample->hizBuild,
                  sample->path == RenderPath::DeferredPbr ? sample->tileCull : 0.0,
                  sample->ssao, sample->path == RenderPath::DeferredPbr ? sample->deferredLight : 0.0,
                  sample->path == RenderPath::DeferredPbr ? sample->ssss : 0.0,
                  sample->skybox, sample->ssr, sample->fluidSim, sample->water, sample->transparent,
                  sample->particleCompute, sample->particleDraw, sample->volumetric, sample->dof,
                  sample->bloom, sample->offscreen ? sample->present : 0.0,
                  sample->fxaa, sample->overlay, sample->total, sample->ssgi, sample->taa,
                  sample->motionBlur, sample->autoExposure, sample->decal, sample->atmosphere,
                  sample->gpuCull, sample->vxgiInject, sample->vxgiTrace, sample->clouds, sample->cloudShadow,
                  sample->ltcLights, sample->vfxCompute, sample->wboit, sample->portal);
    ImGui::SetClipboardText(csv);
}

// ============================================================================
// Unified Mutually-Exclusive Debug View Registry
// ============================================================================
enum class DebugViewId {
    FinalLit = 0,
    // 材质与 G-Buffer
    Albedo,
    WorldNormal,
    Metallic,
    Roughness,
    Ao,
    Emissive,
    GBufferDepth,
    // 阴影与光影
    CsmCascades,
    ContactShadow,
    SsaoRaw,
    SsaoFiltered,
    TileHeatmap,
    LtcOnly,
    GiOnly,
    SssMask,
    SssDelta,
    // 水体与大气
    WaterDepth,
    FluidVelocity,
    FluidFoam,
    TerrainWetness,
    VolumetricFog,
    CloudShadow,
    // 反射与时域
    SsrOnly,
    SsrConfidence,
    Velocity,
    TaaRejection,
    MotionBlurTile,
    DofCoC,
    FxaaEdges,
    BloomOnly,
};

struct DebugViewOption {
    DebugViewId id;
    const char* group;
    const char* label;
};

constexpr DebugViewOption kDebugViews[]{
    {DebugViewId::FinalLit,       nullptr,         "正常画面 (Final Lit)"},
    // 材质与 G-Buffer
    {DebugViewId::Albedo,         "材质与 G-Buffer", "基础色 (Albedo)"},
    {DebugViewId::WorldNormal,    "材质与 G-Buffer", "世界空间法线 (World Normal)"},
    {DebugViewId::Metallic,       "材质与 G-Buffer", "金属度 (Metallic)"},
    {DebugViewId::Roughness,      "材质与 G-Buffer", "粗糙度 (Roughness)"},
    {DebugViewId::Ao,             "材质与 G-Buffer", "环境光遮蔽 (AO)"},
    {DebugViewId::Emissive,       "材质与 G-Buffer", "自发光 (Emissive)"},
    {DebugViewId::GBufferDepth,   "材质与 G-Buffer", "几何缓冲深度 (G-Buffer Depth)"},
    // 阴影与光影
    {DebugViewId::CsmCascades,    "阴影与光影",      "CSM 级联染色"},
    {DebugViewId::ContactShadow,  "阴影与光影",      "接触阴影"},
    {DebugViewId::SsaoRaw,        "阴影与光影",      "SSAO 原始遮蔽"},
    {DebugViewId::SsaoFiltered,   "阴影与光影",      "SSAO 双边滤波后"},
    {DebugViewId::TileHeatmap,    "阴影与光影",      "瓦片光源热力图"},
    {DebugViewId::LtcOnly,        "阴影与光影",      "仅查看 LTC 面光源"},
    {DebugViewId::GiOnly,         "阴影与光影",      "仅查看全局光 (VXGI / SSGI)"},
    {DebugViewId::SssMask,        "阴影与光影",      "仅查看 SSS 遮罩"},
    {DebugViewId::SssDelta,       "阴影与光影",      "仅查看 SSS 散射增量"},
    // 水体与大气
    {DebugViewId::WaterDepth,     "水体与大气",      "水深视图"},
    {DebugViewId::FluidVelocity,  "水体与大气",      "流体速度场"},
    {DebugViewId::FluidFoam,      "水体与大气",      "流体白沫"},
    {DebugViewId::TerrainWetness, "水体与大气",      "地形湿润度图"},
    {DebugViewId::VolumetricFog,  "水体与大气",      "仅查看体积雾"},
    {DebugViewId::CloudShadow,    "水体与大气",      "仅查看云影图"},
    // 反射与时域
    {DebugViewId::SsrOnly,        "反射与时域",      "仅查看 SSR"},
    {DebugViewId::SsrConfidence,  "反射与时域",      "仅查看 SSR 置信度"},
    {DebugViewId::Velocity,       "反射与时域",      "仅查看运动矢量 (Velocity)"},
    {DebugViewId::TaaRejection,   "反射与时域",      "仅查看 TAA 反应/揭露图"},
    {DebugViewId::MotionBlurTile, "反射与时域",      "仅查看 Tile 动态模糊速度"},
    {DebugViewId::DofCoC,         "反射与时域",      "仅查看景深 CoC"},
    {DebugViewId::FxaaEdges,      "反射与时域",      "仅查看 FXAA 边缘"},
    {DebugViewId::BloomOnly,      "反射与时域",      "仅查看 Bloom"},
};

const char* DebugViewLabel(DebugViewId id) {
    for (const auto& opt : kDebugViews) {
        if (opt.id == id) {
            return opt.label;
        }
    }
    return "正常画面 (Final Lit)";
}

void ClearAllDebugViews(RenderSettings& s, std::optional<AaMode>& savedAaMode) {
    s.gbufferView = 0;
    s.pbr.debugView = 0;
    s.shadows.cascades.visualize = false;
    s.contactShadows.viewOnly = false;
    s.ssao.view = SsaoView::Final;
    s.tileHeatmap = false;
    s.ltc.viewOnly = false;
    s.vxgi.viewOnly = false;
    s.ssgi.viewOnly = false;
    s.ssss.debugView = 0;
    s.water.viewDepth = false;
    s.water.fluidDebugView = 0;
    s.terrain.viewWetness = false;
    s.volumetric.viewOnly = false;
    s.clouds.viewShadow = false;
    s.ssr.viewOnly = false;
    s.ssr.viewConfidence = false;
    s.taa.viewVelocity = false;
    s.taa.viewRejection = false;
    s.motionBlur.viewTileVelocity = false;
    s.dof.viewCoC = false;
    s.fxaa.showEdges = false;
    s.bloom.only = false;
    if (savedAaMode) {
        s.aaMode = *savedAaMode;
        s.fxaa.enabled = (s.aaMode == AaMode::Fxaa);
        savedAaMode.reset();
    }
}

DebugViewId DetectDebugView(const RenderSettings& s) {
    const int matView = (s.path == RenderPath::DeferredPbr && s.gbufferView != 0)
        ? s.gbufferView : s.pbr.debugView;
    switch (matView) {
        case 1: return DebugViewId::Albedo;
        case 2: return DebugViewId::WorldNormal;
        case 3: return DebugViewId::Metallic;
        case 4: return DebugViewId::Roughness;
        case 5: return DebugViewId::Ao;
        case 6: return DebugViewId::Emissive;
        case 7: return DebugViewId::GBufferDepth;
        default: break;
    }
    if (s.shadows.cascades.visualize) return DebugViewId::CsmCascades;
    if (s.contactShadows.viewOnly) return DebugViewId::ContactShadow;
    if (s.ssao.view == SsaoView::Raw) return DebugViewId::SsaoRaw;
    if (s.ssao.view == SsaoView::Filtered) return DebugViewId::SsaoFiltered;
    if (s.tileHeatmap) return DebugViewId::TileHeatmap;
    if (s.ltc.viewOnly) return DebugViewId::LtcOnly;
    if (s.vxgi.viewOnly || s.ssgi.viewOnly) return DebugViewId::GiOnly;
    if (s.ssss.debugView == 1) return DebugViewId::SssMask;
    if (s.ssss.debugView == 2) return DebugViewId::SssDelta;
    if (s.water.fluidDebugView == 1 || s.water.viewDepth) return DebugViewId::WaterDepth;
    if (s.water.fluidDebugView == 2) return DebugViewId::FluidVelocity;
    if (s.water.fluidDebugView == 3) return DebugViewId::FluidFoam;
    if (s.terrain.viewWetness) return DebugViewId::TerrainWetness;
    if (s.volumetric.viewOnly) return DebugViewId::VolumetricFog;
    if (s.clouds.viewShadow) return DebugViewId::CloudShadow;
    if (s.ssr.viewOnly) return DebugViewId::SsrOnly;
    if (s.ssr.viewConfidence) return DebugViewId::SsrConfidence;
    if (s.taa.viewVelocity) return DebugViewId::Velocity;
    if (s.taa.viewRejection) return DebugViewId::TaaRejection;
    if (s.motionBlur.viewTileVelocity) return DebugViewId::MotionBlurTile;
    if (s.dof.viewCoC) return DebugViewId::DofCoC;
    if (s.fxaa.showEdges) return DebugViewId::FxaaEdges;
    if (s.bloom.only) return DebugViewId::BloomOnly;
    return DebugViewId::FinalLit;
}

void ApplyDebugView(RenderSettings& s, DebugViewId id, std::optional<AaMode>& savedAaMode) {
    ClearAllDebugViews(s, savedAaMode);
    const auto setMatView = [&](int idx) {
        if (s.path == RenderPath::DeferredPbr) {
            s.gbufferView = idx;
        } else {
            s.pbr.debugView = idx;
        }
    };
    switch (id) {
        case DebugViewId::FinalLit:       break;
        case DebugViewId::Albedo:         setMatView(1); break;
        case DebugViewId::WorldNormal:    setMatView(2); break;
        case DebugViewId::Metallic:       setMatView(3); break;
        case DebugViewId::Roughness:      setMatView(4); break;
        case DebugViewId::Ao:             setMatView(5); break;
        case DebugViewId::Emissive:       setMatView(6); break;
        case DebugViewId::GBufferDepth:   s.gbufferView = 7; break;
        case DebugViewId::CsmCascades:    s.shadows.cascades.visualize = true; break;
        case DebugViewId::ContactShadow:  s.contactShadows.viewOnly = true; break;
        case DebugViewId::SsaoRaw:        s.ssao.view = SsaoView::Raw; break;
        case DebugViewId::SsaoFiltered:   s.ssao.view = SsaoView::Filtered; break;
        case DebugViewId::TileHeatmap:    s.tileHeatmap = true; break;
        case DebugViewId::LtcOnly:
            s.ltc.enabled = true;
            s.ltc.viewOnly = true;
            break;
        case DebugViewId::GiOnly:
            if (s.giMode == GiMode::Ssgi) {
                s.ssgi.viewOnly = true;
            } else {
                if (s.giMode == GiMode::Off) {
                    s.giMode = GiMode::Vxgi;
                }
                s.vxgi.viewOnly = true;
            }
            break;
        case DebugViewId::SssMask:        s.ssss.debugView = 1; break;
        case DebugViewId::SssDelta:       s.ssss.debugView = 2; break;
        case DebugViewId::WaterDepth:
            s.water.viewDepth = true;
            if (s.water.mode == WaterMode::ShallowWaterTess) {
                s.water.fluidDebugView = 1;
            }
            break;
        case DebugViewId::FluidVelocity:  s.water.fluidDebugView = 2; break;
        case DebugViewId::FluidFoam:      s.water.fluidDebugView = 3; break;
        case DebugViewId::TerrainWetness: s.terrain.viewWetness = true; break;
        case DebugViewId::VolumetricFog:  s.volumetric.viewOnly = true; break;
        case DebugViewId::CloudShadow:
            s.clouds.shadows = true;
            s.clouds.viewShadow = true;
            break;
        case DebugViewId::SsrOnly:        s.ssr.viewOnly = true; break;
        case DebugViewId::SsrConfidence:  s.ssr.viewConfidence = true; break;
        case DebugViewId::Velocity:       s.taa.viewVelocity = true; break;
        case DebugViewId::TaaRejection:   s.taa.viewRejection = true; break;
        case DebugViewId::MotionBlurTile: s.motionBlur.viewTileVelocity = true; break;
        case DebugViewId::DofCoC:         s.dof.viewCoC = true; break;
        case DebugViewId::FxaaEdges:
            if (s.aaMode != AaMode::Fxaa) {
                savedAaMode = s.aaMode;
                s.aaMode = AaMode::Fxaa;
            }
            s.fxaa.enabled = true;
            s.fxaa.showEdges = true;
            break;
        case DebugViewId::BloomOnly:
            s.bloom.enabled = true;
            s.bloom.only = true;
            break;
    }
}

// Both sides use the same frame settings, apart from the selected effect.
struct PhotoEffect {
    const char* label;
    const char* baseline;
    const char* enhanced;
    bool (*active)(const RenderSettings&);
    void (*apply)(RenderSettings&, bool);
    bool needsDeferred = true;
    bool needsStaticModels = false;

    bool Available(const RenderSettings& s) const {
        return (!needsDeferred || s.path == RenderPath::DeferredPbr) &&
               (!needsStaticModels || s.useStaticModels);
    }
};

constexpr PhotoEffect kPhotoEffects[]{
    {"方向光阴影", "硬阴影", "PCSS 软阴影",
     [](const RenderSettings& s) { return s.shadows.enabled && s.shadows.pcfMode == 3; },
     [](RenderSettings& s, bool on) {
         s.shadows.enabled = true;
         s.shadows.pcfMode = on ? 3 : 0;
     }, false},
    {"全局光照", "关闭全局光", "VXGI",
     [](const RenderSettings& s) { return s.giMode == GiMode::Vxgi; },
     [](RenderSettings& s, bool on) { s.giMode = on ? GiMode::Vxgi : GiMode::Off; }},
    {"水面（推荐第 2 关）", "传统水面", "SWE 浅水模拟",
     [](const RenderSettings& s) { return s.water.mode == WaterMode::ShallowWaterTess; },
     [](RenderSettings& s, bool on) { s.water.mode = on ? WaterMode::ShallowWaterTess : WaterMode::Legacy; }, false},
    {"体积雾", "关闭体积雾", "Froxel 3D",
     [](const RenderSettings& s) { return s.volumetric.mode == VolumetricMode::Froxel3D; },
     [](RenderSettings& s, bool on) { s.volumetric.mode = on ? VolumetricMode::Froxel3D : VolumetricMode::Off; }},
    {"传送门（推荐第 1、3、5 关）", "能量旋涡", "实时透视",
     [](const RenderSettings& s) { return s.portal.mode == PortalRenderMode::TruePerspective; },
     [](RenderSettings& s, bool on) {
         s.portal.mode = on ? PortalRenderMode::TruePerspective : PortalRenderMode::EnergyVortex;
         s.portal.obliqueClip = on;
     }, false},
    {"屏幕空间反射", "关闭 SSR", "开启 SSR",
     [](const RenderSettings& s) { return s.ssr.opaqueEnabled || s.ssr.waterEnabled; },
     [](RenderSettings& s, bool on) { s.ssr.opaqueEnabled = s.ssr.waterEnabled = on; }},
    {"抗锯齿", "关闭抗锯齿", "TAA",
     [](const RenderSettings& s) { return s.aaMode == AaMode::Taa; },
     [](RenderSettings& s, bool on) {
         s.aaMode = on ? AaMode::Taa : AaMode::Off;
         s.fxaa.enabled = false;
     }},
    {"景深", "关闭景深", "全景移轴",
     [](const RenderSettings& s) { return s.dof.enabled && s.dof.mode == DofMode::TiltShiftOverview; },
     [](RenderSettings& s, bool on) {
         // Tower autofocus has zero weight in the overview.
         s.dof.enabled = on;
         if (on) s.dof.mode = DofMode::TiltShiftOverview;
     }},
    {"几何提交", "CPU 逐物体", "GPU MDI",
     [](const RenderSettings& s) { return s.gpuDriven.enabled; },
     [](RenderSettings& s, bool on) { s.gpuDriven.enabled = on; }, true, true},
};

void PhotoFieldLabel(const char* label) {
    const float width = ImGui::GetContentRegionAvail().x;
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(UiTheme::kAccentCyan, "%s", label);
    if (width > 29.0F * ImGui::GetFontSize()) {
        const float labelWidth = ImGui::CalcTextSize("摄影对比 (H)").x;
        ImGui::SameLine(0.0F, ImGui::GetStyle().ItemSpacing.x + labelWidth - ImGui::GetItemRectSize().x);
    }
}

void DrawPhotoControls(const RenderSettings& settings, std::size_t& effect) {
    if (!kPhotoEffects[effect].Available(settings)) effect = 0;
    PhotoFieldLabel("摄影对比 (H)");
    ImGui::SetNextItemWidth(-1.0F);
    char preview[128];
    const auto& current = kPhotoEffects[effect];
    std::snprintf(preview, sizeof(preview), "%s    %s / %s",
                  current.label, current.baseline, current.enhanced);
    if (ImGui::BeginCombo("##PhotoEffect", preview, ImGuiComboFlags_HeightLarge)) {
        for (std::size_t i = 0; i < std::size(kPhotoEffects); ++i) {
            const auto& item = kPhotoEffects[i];
            ImGui::BeginDisabled(!item.Available(settings));
            if (ImGui::Selectable(item.label, i == effect)) effect = i;
            if (i == effect) ImGui::SetItemDefaultFocus();
            ImGui::EndDisabled();
        }
        ImGui::EndCombo();
    }
}

// Keep a short recording sequence. The full registry remains available in F1.
constexpr DebugViewId kPhotoViews[]{
    DebugViewId::FinalLit, DebugViewId::Albedo, DebugViewId::WorldNormal, DebugViewId::GBufferDepth,
    DebugViewId::CsmCascades, DebugViewId::GiOnly, DebugViewId::TileHeatmap, DebugViewId::WaterDepth,
    DebugViewId::FluidVelocity, DebugViewId::TerrainWetness, DebugViewId::VolumetricFog,
    DebugViewId::SsrOnly, DebugViewId::Velocity,
};

int StepPhotoView(DebugViewId current, int direction, const RenderSettings& s, bool hasWater) {
    constexpr int count = static_cast<int>(std::size(kPhotoViews));
    const auto found = std::find(std::begin(kPhotoViews), std::end(kPhotoViews), current);
    int index = found == std::end(kPhotoViews) ? 0 : static_cast<int>(found - std::begin(kPhotoViews));
    do {
        index = (index + direction + count) % count;
        const auto view = kPhotoViews[index];
        if (view == DebugViewId::FinalLit || view == DebugViewId::CsmCascades) return index;
        if (view == DebugViewId::WaterDepth || view == DebugViewId::FluidVelocity) {
            if (hasWater && s.water.mode == WaterMode::ShallowWaterTess) return index;
            continue;
        }
        if (view == DebugViewId::TerrainWetness && !s.terrain.dynamicWetness) continue;
        if (s.path == RenderPath::DeferredPbr) return index;
    } while (true);
}

void DrawUnifiedDebugViewCombo(RenderSettings& settings, std::optional<AaMode>& savedAaMode) {
    const DebugViewId current = DetectDebugView(settings);
    PhotoFieldLabel("调试视图 [ ]");
    const float resetBtnW = current == DebugViewId::FinalLit ? 0.0F :
        ImGui::CalcTextSize("恢复正常").x + ImGui::GetStyle().FramePadding.x * 2 + ImGui::GetStyle().ItemSpacing.x;
    ImGui::SetNextItemWidth(-1.0F - resetBtnW);
    if (ImGui::BeginCombo("##DebugView", DebugViewLabel(current), ImGuiComboFlags_HeightLarge)) {
        const char* lastGroup = nullptr;
        for (const auto& opt : kDebugViews) {
            if (opt.group != lastGroup) {
                lastGroup = opt.group;
                if (lastGroup != nullptr) {
                    ImGui::SeparatorText(lastGroup);
                }
            }
            const bool selected = (opt.id == current);
            if (ImGui::Selectable(opt.label, selected)) {
                ApplyDebugView(settings, opt.id, savedAaMode);
            }
            if (selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    if (current != DebugViewId::FinalLit) {
        ImGui::SameLine();
        if (ImGui::SmallButton("恢复正常")) {
            ApplyDebugView(settings, DebugViewId::FinalLit, savedAaMode);
        }
    }
    if (current == DebugViewId::SssMask) {
        ImGui::TextDisabled("橙色：果冻巨菇 | 玫红：怪物皮肤 | 黑：非散射材质");
    } else if (current == DebugViewId::SssDelta) {
        ImGui::TextDisabled("暖橙红：渗入暗面散射增量 | 冷青蓝：亮面能量守恒让渡");
    } else if (current == DebugViewId::DofCoC) {
        ImGui::TextDisabled("绿：合焦  红：近景  蓝：远景");
    } else if (current == DebugViewId::TaaRejection) {
        ImGui::TextDisabled("红：反应遮罩 (动态/半透明)  绿：深度解遮挡揭露");
    }
}

// ============================================================================
// Persistent Compact Top Bar
// ============================================================================
bool DrawTopHeader(RenderSettings& settings, const GpuTimer& timer, const CinematicCamera& cinematic,
                   CinematicControls& cinematicControls, const std::vector<LevelFile>& levels,
                   std::string_view activeKey, const char* activeName, std::optional<std::size_t>& requestedLevel,
                   bool& editorToggle, std::optional<AaMode>& savedAaMode, bool& expertMode,
                   int& uiScaleIndex, bool& showOrientationGizmo) {
    const auto* rendererStr = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    const double gpuMs = timer.Latest() ? timer.Latest()->total : 0.0;
    ImGui::TextColored(UiTheme::kAccentCyan, "%s", rendererStr ? rendererStr : "未知 GPU");
    ImGui::SameLine();
    ImGui::TextDisabled("|  %.1f FPS  |  GPU %.2f ms", ImGui::GetIO().Framerate, gpuMs);

    // Level selector + Cinematic button on one compact line (auto-wraps on very narrow windows)
    const float avail = ImGui::GetContentRegionAvail().x;
    const char* tourLabel = cinematic.Active() ? "停止巡游 (F9)" : "电影巡游 (F9)";
    const float tourBtnW = ImGui::CalcTextSize(tourLabel).x + 2.0F * ImGui::GetStyle().FramePadding.x + 8.0F;
    const float comboW = std::max(120.0F, avail - tourBtnW - 110.0F);
    ImGui::PushItemWidth(comboW);
    const auto current = std::find_if(levels.begin(), levels.end(), [&](const LevelFile& level) {
        return level.key == activeKey;
    });
    const char* label = current == levels.end() ? activeName : current->label.c_str();
    if (ImGui::BeginCombo("关卡 (F4)", label)) {
        for (std::size_t i = 0; i < levels.size(); ++i) {
            ImGui::PushID(levels[i].key.c_str());
            if (ImGui::Selectable(levels[i].label.c_str(), levels[i].key == activeKey)) requestedLevel = i;
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    ImGui::PopItemWidth();
    if (avail >= 330.0F) {
        ImGui::SameLine();
    }
    if (ImGui::Button(tourLabel)) {
        cinematicControls.toggleRequested = true;
    }

    UiTheme::PushAmberButton();
    if (ImGui::Button("自制关卡工作台 (F3)")) editorToggle = true;
    UiTheme::PopAccentButton();
    const auto& style = ImGui::GetStyle();
    const float checksWidth = ImGui::CalcTextSize("展开专家参数").x + ImGui::CalcTextSize("常显 3D 方位罗盘").x +
                              2.0F * (ImGui::GetFrameHeight() + style.ItemInnerSpacing.x) + style.ItemSpacing.x;
    if (avail >= ImGui::GetItemRectSize().x + style.ItemSpacing.x + checksWidth) ImGui::SameLine();
    bool layoutChanged = ImGui::Checkbox("展开专家参数", &expertMode);
    if (avail >= checksWidth) ImGui::SameLine();
    ImGui::Checkbox("常显 3D 方位罗盘", &showOrientationGizmo);

    // Quality Preset buttons (auto-wrapping on narrow windows)
    const QualityPreset activePreset = DetectQualityPreset(settings);
    constexpr const char* kPresetLabels[]{"传统基线", "高画质", "极致", "自定义"};
    const float rowAvail = ImGui::GetContentRegionAvail().x;
    float rowWidth = 0.0F;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("画质预设");
    rowWidth = ImGui::CalcTextSize("画质预设").x;
    for (int i = 0; i < 4; ++i) {
        const bool isActive = (static_cast<int>(activePreset) == i);
        const float btnW = ImGui::CalcTextSize(kPresetLabels[i]).x + 2.0F * style.FramePadding.x + 6.0F;
        if (rowWidth > 0.0F && rowWidth + style.ItemSpacing.x + btnW <= rowAvail) {
            ImGui::SameLine();
            rowWidth += style.ItemSpacing.x + btnW;
        } else {
            rowWidth = btnW;
        }
        if (isActive) {
            UiTheme::PushCyanActiveButton();
        }
        if (i == 3) {
            ImGui::BeginDisabled(true);
            ImGui::SmallButton(kPresetLabels[i]);
            ImGui::EndDisabled();
        } else if (ImGui::SmallButton(kPresetLabels[i])) {
            savedAaMode.reset();
            ApplyQualityPreset(settings, static_cast<QualityPreset>(i));
        }
        if (isActive) {
            UiTheme::PopAccentButton();
        }
    }

    // UI Scale preset row (90% / 100% / 115% / 130%)
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("界面缩放");
    float scaleRowW = ImGui::CalcTextSize("界面缩放").x;
    for (int i = 0; i < 4; ++i) {
        const bool isActive = (uiScaleIndex == i);
        const float btnW = ImGui::CalcTextSize(kUiScaleLabels[i]).x + 2.0F * style.FramePadding.x + 6.0F;
        if (scaleRowW + style.ItemSpacing.x + btnW <= rowAvail) {
            ImGui::SameLine();
            scaleRowW += style.ItemSpacing.x + btnW;
        } else {
            scaleRowW = btnW;
        }
        if (isActive) UiTheme::PushCyanActiveButton();
        if (ImGui::SmallButton(kUiScaleLabels[i])) {
            uiScaleIndex = i;
            layoutChanged = true;
        }
        if (isActive) UiTheme::PopAccentButton();
    }

    return layoutChanged;
}

// ============================================================================
// Showcase Mode (Default 1-Screen Presentation Layout)
// ============================================================================
void DrawShowcaseMode(RenderSettings& settings, const GpuTimer& timer,
                      CinematicControls& cinematicControls, std::optional<AaMode>& savedAaMode) {
    ImGui::SeparatorText("核心渲染系统总开关");
    const bool deferredReady = settings.path != RenderPath::Legacy;
    const int cols = ImGui::GetContentRegionAvail().x >= 350.0F ? 2 : 1;
    if (ImGui::BeginTable("ShowcaseMasterToggles", cols, ImGuiTableFlags_SizingStretchSame)) {
        // 1. 阴影系统
        ImGui::TableNextColumn();
        bool shadowsOn = settings.shadows.enabled;
        if (ImGui::Checkbox("阴影系统 (CSM / PCSS / 聚光灯)", &shadowsOn)) {
            settings.shadows.enabled = shadowsOn;
            settings.spotShadows.enabled = shadowsOn && deferredReady;
            settings.contactShadows.enabled = shadowsOn && (settings.path == RenderPath::DeferredPbr);
        }

        // 2. 世界空间全局光 (VXGI)
        ImGui::TableNextColumn();
        bool vxgiOn = settings.giMode != GiMode::Off;
        ImGui::BeginDisabled(settings.path != RenderPath::DeferredPbr);
        if (ImGui::Checkbox("世界空间全局光 (VXGI)", &vxgiOn)) {
            settings.giMode = vxgiOn ? GiMode::Vxgi : GiMode::Off;
        }
        ImGui::EndDisabled();

        // 3. 物理水体与湿地
        ImGui::TableNextColumn();
        bool waterOn = (settings.water.mode == WaterMode::ShallowWaterTess) || settings.terrain.dynamicWetness;
        if (ImGui::Checkbox("物理水体与湿地 (SWE / 干湿)", &waterOn)) {
            settings.water.mode = waterOn ? WaterMode::ShallowWaterTess : WaterMode::Legacy;
            settings.terrain.dynamicWetness = waterOn && deferredReady;
        }

        // 4. 大气云雾
        ImGui::TableNextColumn();
        bool atmoOn = (settings.atmosphere.mode == SkyMode::Hillaire2020) ||
                      settings.clouds.enabled || (settings.volumetric.mode != VolumetricMode::Off);
        ImGui::BeginDisabled(!deferredReady);
        if (ImGui::Checkbox("大气云雾 (大气 / 云 / Froxel)", &atmoOn)) {
            settings.atmosphere.mode = atmoOn ? SkyMode::Hillaire2020 : SkyMode::LegacyHdri;
            settings.atmosphere.dynamicIbl = atmoOn;
            settings.atmosphere.sunTransmittance = atmoOn;
            settings.clouds.enabled = atmoOn;
            settings.clouds.shadows = atmoOn;
            settings.volumetric.mode = atmoOn ? VolumetricMode::Froxel3D : VolumetricMode::Off;
        }
        ImGui::EndDisabled();

        // 5. 门中门实时传送门
        ImGui::TableNextColumn();
        bool portalOn = (settings.portal.mode == PortalRenderMode::TruePerspective);
        if (ImGui::Checkbox("门中门实时传送门 (Oblique)", &portalOn)) {
            settings.portal.mode = portalOn ? PortalRenderMode::TruePerspective : PortalRenderMode::EnergyVortex;
            settings.portal.obliqueClip = portalOn;
        }

        // 6. 电影后处理
        ImGui::TableNextColumn();
        bool postOn = (settings.aaMode == AaMode::Taa) || settings.dof.enabled ||
                      settings.bloom.enabled || settings.autoExposure.enabled ||
                      settings.colorGrading.lutEnabled;
        ImGui::BeginDisabled(!settings.UsesHdr() || !deferredReady);
        if (ImGui::Checkbox("电影后处理 (TAA / DoF / LUT)", &postOn)) {
            savedAaMode.reset();
            settings.aaMode = postOn ? AaMode::Taa : AaMode::Off;
            settings.fxaa.enabled = false;
            settings.dof.enabled = postOn;
            settings.bloom.enabled = postOn;
            settings.motionBlur.enabled = postOn;
            settings.autoExposure.enabled = postOn;
            settings.colorGrading.lutEnabled = postOn;
            settings.colorGrading.vignetteIntensity = postOn ? 0.15F : 0.0F;
        }
        ImGui::EndDisabled();

        ImGui::EndTable();
    }

    ImGui::SeparatorText("现场演示快捷条");
    ImGui::PushItemWidth(std::max(100.0F, ImGui::GetContentRegionAvail().x - 135.0F));
    ImGui::SliderFloat("太阳仰角##showcaseSun", &settings.shadows.elevation, -5.0F, 85.0F, "%.1f 度",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::PopItemWidth();
    ImGui::Checkbox("暂停时继续巡游", &cinematicControls.continuePaused);
    if (ImGui::GetContentRegionAvail().x >= 320.0F) {
        ImGui::SameLine();
    }
    ImGui::BeginDisabled(!timer.Latest().has_value());
    if (ImGui::SmallButton("复制性能数据 (CSV)##showcaseCsv")) {
        CopyGpuCsvToClipboard(timer);
    }
    ImGui::EndDisabled();
}

// ============================================================================
// Expert Tab 1: 几何与裁剪
// ============================================================================
void DrawExpertTabGeometry(RenderSettings& settings, const GpuDrivenStats& stats, const HiZPyramid* hiz,
                           int activeDecals) {
    ImGui::PushItemWidth(std::max(94.0F, ImGui::GetContentRegionAvail().x - 170.0F));

    if (ImGui::CollapsingHeader("基础几何模式", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Checkbox("使用静态 glTF 模型", &settings.useStaticModels);
        ImGui::SameLine();
        ImGui::Checkbox("不透明物体线框", &settings.wireframe);
    }

    if (ImGui::CollapsingHeader("GPU 驱动渲染与 Hi-Z 遮挡剔除", ImGuiTreeNodeFlags_DefaultOpen)) {
        const bool deferredStatic = settings.path == RenderPath::DeferredPbr && settings.useStaticModels;
        ImGui::BeginDisabled(!deferredStatic);
        int pathIdx = settings.gpuDriven.enabled ? 1 : 0;
        if (ImGui::Combo("几何提交路径", &pathIdx, "传统逐物体提交 (CPU)\0GPU 驱动间接绘制 (MDI)\0")) {
            settings.gpuDriven.enabled = (pathIdx == 1);
        }
        ImGui::BeginDisabled(!settings.gpuDriven.enabled);
        ImGui::Checkbox("启用 GPU 视锥剔除 (Frustum Culling)", &settings.gpuDriven.frustumCulling);
        ImGui::Checkbox("启用 Hi-Z 遮挡剔除 (Two-Pass)", &settings.gpuDriven.occlusionCulling);
        ImGui::Checkbox("冻结剔除视锥 (Freeze Cull Frustum)", &settings.gpuDriven.freezeCullFrustum);
        ImGui::EndDisabled();
        ImGui::SliderInt("压力测试外围实例数", &settings.gpuDriven.stressInstances, 0, 2048, "%d",
                         ImGuiSliderFlags_AlwaysClamp);

        ImGui::SeparatorText("实时几何提交与剔除统计");
        ImGui::Text("静态 Draw Call 次数: %d", stats.staticDrawCalls);
        ImGui::Text("总静态实例数: %d 物件 (%d 子网格)", stats.totalObjectInstances, stats.totalSubmeshInstances);
        ImGui::Text("视锥剔除: %d | Hi-Z 遮挡剔除: %d", stats.frustumCulledInstances, stats.occlusionCulledInstances);
        ImGui::Text("最终绘制: %d (总剔除 %.1f%%, Pass 2 补画 %d)",
                    stats.visibleSubmeshInstances, stats.cullRatioPercent, stats.pass2VisibleInstances);

        if (hiz != nullptr && hiz->IsValid() && hiz->PreviewTexture() != 0) {
            ImGui::SeparatorText("Hi-Z 深度金字塔预览（左 Min / 右 Max）");
            const int maxPreviewMip = std::min(6, std::max(0, hiz->MipCount() - 1));
            ImGui::SliderInt("Mip 层级##hizMip", &settings.gpuDriven.hizPreviewMip, 0, maxPreviewMip, "Mip %d",
                             ImGuiSliderFlags_AlwaysClamp);
            const float avail = std::max(120.0F, ImGui::GetContentRegionAvail().x);
            const float w = std::min(avail, 256.0F);
            ImGui::Image(static_cast<ImTextureID>(hiz->PreviewTexture()), {w, w * 9.0F / 16.0F}, {0, 1}, {1, 0});
        }
        ImGui::EndDisabled();
        if (!deferredStatic) {
            ImGui::TextDisabled("GPU 驱动 MDI 需要延迟 PBR 且启用静态 glTF 模型。");
        }
    }

    if (ImGui::CollapsingHeader("地形 PBR 阵列与视差遮蔽 (POM)")) {
        const bool pbrReady = settings.path != RenderPath::Legacy;
        auto& t = settings.terrain;
        ImGui::BeginDisabled(!pbrReady);
        ImGui::Checkbox("启用地形 4 通道 Height-Lerp PBR", &t.enabled);
        ImGui::BeginDisabled(!t.enabled);
        ImGui::SliderFloat("高度混合锐度 (Blend Depth)", &t.heightBlendDepth, 0.03F, 0.60F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("功能格色标保留强度", &t.markerPreserve, 0.00F, 1.00F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();

        ImGui::Separator();
        auto& pom = settings.pom;
        ImGui::Checkbox("启用视差遮蔽 (POM)", &pom.enabled);
        ImGui::BeginDisabled(!pom.enabled);
        ImGui::Checkbox("启用凹槽自阴影", &pom.selfShadow);
        ImGui::SliderFloat("凹凸深度", &pom.depth, 0.0F, 0.16F, "%.3f 单位", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderInt("最大步数##pom", &pom.maxLayers, pom.minLayers, 28, "%d", ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        if (!pbrReady) {
            ImGui::TextDisabled("地形 PBR 阵列与 POM 需要延迟 PBR 路径。");
        }
    }

    if (ImGui::CollapsingHeader("G-Buffer 延迟贴花 (Deferred Decals)")) {
        const bool deferredHdr = settings.path == RenderPath::DeferredPbr && settings.UsesHdr();
        ImGui::BeginDisabled(!deferredHdr);
        ImGui::Checkbox("启用延迟贴花 (Deferred Decals)", &settings.decals.enabled);
        ImGui::BeginDisabled(!settings.decals.enabled);
        ImGui::Checkbox("共鸣裂纹", &settings.decals.resonance);
        ImGui::SameLine();
        ImGui::Checkbox("冰霜冻痕", &settings.decals.frost);
        ImGui::SameLine();
        ImGui::Checkbox("战斗焦痕", &settings.decals.scorch);
        ImGui::Checkbox("显示贴花包围盒线框", &settings.decals.showBounds);
        ImGui::Text("当前活跃贴花数: %d", activeDecals);
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        if (!deferredHdr) {
            ImGui::TextDisabled("延迟贴花需要延迟 PBR + HDR 路径。");
        }
    }

    ImGui::PopItemWidth();
}

// ============================================================================
// Expert Tab 2: 光照与阴影
// ============================================================================
void DrawShadowPreview(const ShadowMap& shadowMap, bool renderedShadows, int& previewMode) {
    if (!renderedShadows) {
        ImGui::TextDisabled("阴影深度图尚未生成");
        return;
    }
    ImGui::Text("阴影深度图（每层 %d x %d）", ShadowMap::kResolution, ShadowMap::kResolution);
    if (shadowMap.PassCount() == 1) {
        const float side = std::min(185.0F, ImGui::GetContentRegionAvail().x);
        ImGui::Image(static_cast<ImTextureID>(shadowMap.DepthTexture()), {side, side}, {0, 1}, {1, 0});
        return;
    }

    ImGui::Combo("预览层", &previewMode, "全部（2 x 2）\0第 0 层\0第 1 层\0第 2 层\0第 3 层\0");
    const float width = ImGui::GetContentRegionAvail().x;
    const auto drawLayer = [&](int layer, float side) {
        ImGui::BeginGroup();
        ImGui::Text("第 %d 层 · %.1f 单位", layer, shadowMap.CascadeSplits()[layer]);
        ImGui::Image(static_cast<ImTextureID>(shadowMap.CascadePreview(layer)), {side, side}, {0, 1}, {1, 0});
        ImGui::EndGroup();
    };
    if (previewMode == 0) {
        const float side = std::min(142.0F, (width - ImGui::GetStyle().ItemSpacing.x) * 0.5F);
        for (int layer = 0; layer < kCascadeCount; ++layer) {
            if (layer % 2 != 0) {
                ImGui::SameLine();
            }
            drawLayer(layer, side);
        }
    } else {
        drawLayer(previewMode - 1, std::min(208.0F, width));
    }
}

void DrawExpertTabLighting(RenderSettings& settings, const RenderPipeline& pipeline, const GpuTimer& timer,
                           const ShadowMap& shadowMap, const SpotShadowAtlas& spotShadows, const PbrRenderer& pbr,
                           const Vxgi& voxels, int activeLights, int activeLtcLights, int& previewMode) {
    ImGui::PushItemWidth(std::max(94.0F, ImGui::GetContentRegionAvail().x - 168.0F));

    if (ImGui::CollapsingHeader("渲染路径、PBR 与 IBL 环境光", ImGuiTreeNodeFlags_DefaultOpen)) {
        int path = static_cast<int>(settings.path);
        if (ImGui::Combo("渲染路径", &path, "传统基线 (Legacy)\0延迟 PBR\0")) {
            settings.path = static_cast<RenderPath>(path);
        }
        ImGui::BeginDisabled(settings.path != RenderPath::DeferredPbr);
        int mode = static_cast<int>(settings.deferredMode);
        if (ImGui::Combo("延迟光照裁剪", &mode, "全屏遍历\0瓦片光源裁剪 (Tiled)\0")) {
            settings.deferredMode = static_cast<DeferredMode>(mode);
        }
        const auto tiles = pipeline.TileGrid();
        ImGui::Text("%d x %d 个瓦片（每块 %d x %d 像素）", tiles.x, tiles.y,
                    TileLights::kTileSize, TileLights::kTileSize);
        ImGui::BeginDisabled(!settings.tileHeatmap);
        ImGui::SliderFloat("瓦片热力图不透明度", &settings.heatmapOpacity, 0.0F, 1.0F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
        ImGui::EndDisabled();

        ImGui::Separator();
        bool hdr = settings.UsesHdr();
        ImGui::BeginDisabled(settings.path == RenderPath::DeferredPbr);
        if (ImGui::Checkbox("使用离屏 HDR", &hdr)) {
            settings.offscreen = hdr;
        }
        ImGui::EndDisabled();
        ImGui::Checkbox("开启 IBL 漫反射", &settings.pbr.diffuse);
        ImGui::SameLine();
        ImGui::Checkbox("开启 IBL 镜面反射", &settings.pbr.specular);
        ImGui::Checkbox("显示天空盒", &settings.pbr.skybox);
        ImGui::SameLine();
        ImGui::Checkbox("显示 PBR 校准球阵", &settings.pbr.calibration);
        ImGui::SliderFloat("太阳光强度", &settings.pbr.sunIntensity, 0.0F, 8.0F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("IBL 强度", &settings.pbr.iblIntensity, 0.0F, 3.0F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("法线贴图强度", &settings.pbr.normalStrength, 0.0F, 2.0F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        const auto& ibl = pbr.Ibl();
        ImGui::Text("环境光来源：%s", ibl.ExternalHdr() ? "外部 HDR 文件" : "程序生成 HDR 天空");
        if (const auto elapsed = ibl.PrecomputeMilliseconds()) {
            ImGui::Text("IBL 预计算耗时 %.1f ms", *elapsed);
        }
        ImGui::TextUnformatted("BRDF 积分查找表（红/绿）");
        ImGui::Image(static_cast<ImTextureID>(ibl.BrdfTexture()), {128, 128}, {0, 1}, {1, 0});
    }

    if (ImGui::CollapsingHeader("方向光阴影 (CSM / PCSS)")) {
        auto& sh = settings.shadows;
        ImGui::Checkbox("开启方向光阴影", &sh.enabled);
        int smMode = sh.cascaded ? 1 : 0;
        if (ImGui::Combo("阴影模式", &smMode, "单级阴影\0四级级联阴影 (CSM)\0")) {
            sh.cascaded = smMode == 1;
        }
        int resIdx = sh.resolution <= 1024 ? 0 : 1;
        if (ImGui::Combo("阴影分辨率", &resIdx, "1024x1024\0" "2048x2048\0")) {
            sh.resolution = resIdx == 0 ? 1024 : 2048;
        }
        if (ImGui::BeginTabBar("ExpertShadowTabs")) {
            if (ImGui::BeginTabItem("光照与滤波")) {
                ImGui::SliderFloat("光源方位角", &sh.azimuth, -180.0F, 180.0F, "%.1f 度",
                                   ImGuiSliderFlags_AlwaysClamp);
                ImGui::SliderFloat("光源仰角", &sh.elevation, -5.0F, 85.0F, "%.1f 度",
                                   ImGuiSliderFlags_AlwaysClamp);
                ImGui::SliderFloat("常量偏移", &sh.bias, 0.0F, 0.003F, "%.5f", ImGuiSliderFlags_AlwaysClamp);
                ImGui::SliderFloat("斜率偏移", &sh.slopeBias, 0.0F, 0.006F, "%.5f", ImGuiSliderFlags_AlwaysClamp);
                ImGui::Combo("滤波模式", &sh.pcfMode, "硬阴影\0PCF 3x3\0PCF 5x5\0PCSS\0");
                if (sh.pcfMode == 3) {
                    ImGui::SliderFloat("光源尺寸", &sh.lightSize, 0.005F, 0.30F, "%.3f",
                                       ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SliderFloat("最大滤波半径", &sh.maxFilterRadius, 0.04F, 1.20F, "%.2f 单位",
                                       ImGuiSliderFlags_AlwaysClamp);
                    if (sh.cascaded) {
                        ImGui::Checkbox("各级采用不同滤波", &sh.tieredFilter);
                        ImGui::BeginDisabled(!sh.tieredFilter);
                        int tierIdx = sh.pcssMaxCascade == 0 ? 0 : (sh.pcssMaxCascade == 1 ? 1 : 2);
                        if (ImGui::Combo("PCSS 覆盖级数", &tierIdx, "仅第 0 层\0第 0 至 1 层\0全部四层\0")) {
                            sh.pcssMaxCascade = tierIdx == 0 ? 0 : (tierIdx == 1 ? 1 : 3);
                        }
                        ImGui::EndDisabled();
                    }
                } else if (sh.pcfMode != 0) {
                    if (sh.cascaded) {
                        ImGui::SliderFloat("PCF 半径##worldPcfRadius", &sh.worldPcfRadius, 0.002F, 0.10F,
                                           "%.3f 单位", ImGuiSliderFlags_AlwaysClamp);
                    } else {
                        ImGui::SliderFloat("PCF 半径##texelPcfRadius", &sh.pcfRadius, 0.25F, 4.0F,
                                           "%.2f 纹素", ImGuiSliderFlags_AlwaysClamp);
                    }
                }
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("级联参数")) {
                ImGui::BeginDisabled(!sh.cascaded);
                auto& cascades = sh.cascades;
                ImGui::SliderFloat("级联分割权重", &cascades.lambda, 0.0F, 1.0F, "%.2f",
                                   ImGuiSliderFlags_AlwaysClamp);
                ImGui::SliderFloat("阴影最远距离", &cascades.maxDistance, 12.0F, 64.0F, "%.1f 单位",
                                   ImGuiSliderFlags_AlwaysClamp);
                ImGui::Checkbox("稳定阴影（包围球、纹素对齐）", &cascades.stabilize);
                ImGui::Checkbox("混合级联交界", &cascades.blend);
                ImGui::EndDisabled();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("深度预览")) {
                DrawShadowPreview(shadowMap, sh.enabled, previewMode);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }

    if (ImGui::CollapsingHeader("聚光灯阴影图集、接触阴影与 SSAO")) {
        auto& spot = settings.spotShadows;
        const bool pbrReady = settings.path != RenderPath::Legacy;
        ImGui::SeparatorText("聚光灯阴影图集 (4 x 4 Atlas)");
        ImGui::BeginDisabled(!pbrReady);
        ImGui::Checkbox("开启聚光灯阴影", &spot.enabled);
        ImGui::Checkbox("开启体积光阴影", &spot.volumetricShadows);
        ImGui::SliderFloat("聚光灯阴影偏移", &spot.bias, 0.0002F, 0.0100F, "%.4f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::Text("图集占用 %d / %d（2048 x 2048）",
                    spotShadows.ActiveSlotCount(), SpotShadowAtlas::kMaxSlots);
        if (spot.enabled && spotShadows.ActiveSlotCount() > 0) {
            const float side = std::min(200.0F, ImGui::GetContentRegionAvail().x);
            ImGui::Image(static_cast<ImTextureID>(spotShadows.UpdatePreview()), {side, side}, {0, 1}, {1, 0});
            const auto origin = ImGui::GetItemRectMin();
            auto* draw = ImGui::GetWindowDrawList();
            for (int i = 1; i < SpotShadowAtlas::kGridSize; ++i) {
                const float offset = side * static_cast<float>(i) / SpotShadowAtlas::kGridSize;
                constexpr ImU32 lineColor = IM_COL32(73, 132, 181, 180);
                draw->AddLine({origin.x + offset, origin.y}, {origin.x + offset, origin.y + side}, lineColor);
                draw->AddLine({origin.x, origin.y + offset}, {origin.x + side, origin.y + offset}, lineColor);
            }
        }
        ImGui::EndDisabled();

        ImGui::SeparatorText("屏幕空间接触阴影 (Contact Shadows)");
        const bool deferredHdr = settings.path == RenderPath::DeferredPbr && settings.UsesHdr();
        ImGui::BeginDisabled(!deferredHdr);
        ImGui::Checkbox("启用接触阴影", &settings.contactShadows.enabled);
        ImGui::BeginDisabled(!settings.contactShadows.enabled && !settings.contactShadows.viewOnly);
        ImGui::SliderInt("步进次数##contact", &settings.contactShadows.steps, 6, 16, "%d",
                         ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("追踪距离##contact", &settings.contactShadows.maxDistance, 0.10F, 1.00F, "%.2f 单位",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("厚度容差##contact", &settings.contactShadows.thickness, 0.02F, 0.25F, "%.3f 单位",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("阴影强度##contact", &settings.contactShadows.intensity, 0.0F, 1.0F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();

        ImGui::SeparatorText("环境光遮蔽 (SSAO)");
        auto& ao = settings.ssao;
        ImGui::Checkbox("开启 SSAO", &ao.enabled);
        ImGui::SliderFloat("采样半径##ssao", &ao.radius, 0.15F, 2.0F, "%.2f 单位",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("遮蔽偏移##ssao", &ao.bias, 0.0F, 0.18F, "%.3f 单位", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("遮蔽指数##ssao", &ao.power, 0.5F, 4.0F, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        if ((ao.enabled || ao.view != SsaoView::Final) && pipeline.SsaoPreviewTexture(true)) {
            const auto extent = pipeline.Size();
            if (extent.x > 0 && extent.y > 0) {
                const float side = std::min(144.0F, (ImGui::GetContentRegionAvail().x -
                                                    ImGui::GetStyle().ItemSpacing.x) * 0.5F);
                const ImVec2 size{side, side * static_cast<float>(extent.y) / extent.x};
                for (const bool raw : {true, false}) {
                    if (!raw) {
                        ImGui::SameLine();
                    }
                    ImGui::BeginGroup();
                    ImGui::TextUnformatted(raw ? "原始遮蔽" : "双边滤波后");
                    ImGui::Image(static_cast<ImTextureID>(pipeline.SsaoPreviewTexture(raw)), size, {0, 1}, {1, 0});
                    ImGui::EndGroup();
                }
            }
        }
        ImGui::EndDisabled();
    }

    if (ImGui::CollapsingHeader("动态多光源与 LTC 多边形面光源")) {
        auto& lights = settings.lights;
        ImGui::SeparatorText("点光源与聚光灯");
        ImGui::BeginDisabled(settings.path == RenderPath::Legacy);
        ImGui::Checkbox("开启动态光源", &lights.enabled);
        ImGui::BeginDisabled(!lights.enabled);
        ImGui::Checkbox("塔的聚光灯", &lights.towers);
        ImGui::SliderFloat("塔灯强度", &lights.towerIntensity, 0.0F, 16.0F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::Checkbox("投射物光源", &lights.projectiles);
        ImGui::SliderFloat("投射物灯强度", &lights.projectileIntensity, 0.0F, 10.0F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::Checkbox("共鸣地板光源", &lights.resonance);
        ImGui::SliderFloat("共鸣灯强度", &lights.resonanceIntensity, 0.0F, 6.0F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderInt("额外压力测试灯", &lights.extra, 0, LightSettings::kMaxStressLights,
                         "%d", ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
        ImGui::Text("活跃光源 %d 盏", activeLights);
        ImGui::EndDisabled();

        ImGui::SeparatorText("多边形面光源 (LTC)");
        auto& ltc = settings.ltc;
        ImGui::Checkbox("启用 LTC 多边形面光源", &ltc.enabled);
        ImGui::BeginDisabled(!ltc.enabled);
        ImGui::Checkbox("启用水面 LTC 反射", &ltc.water);
        ImGui::SameLine();
        ImGui::Checkbox("双面发光", &ltc.twoSided);
        ImGui::Checkbox("显示 LTC 演示大光板", &ltc.demo);
        ImGui::SliderFloat("面光源强度", &ltc.intensity, 0.0F, 3.0F);
        if (ltc.demo) {
            ImGui::SliderFloat("演示光板尺寸", &ltc.panelSize, 0.25F, 1.8F);
            ImGui::SliderFloat("演示光板亮度", &ltc.panelPower, 1.0F, 24.0F);
            ImGui::Checkbox("显示 PBR 校准球阵##ltc", &settings.pbr.calibration);
        }
        ImGui::EndDisabled();
        ImGui::Text("活跃面光源 %d / %d", activeLtcLights, LtcAreaLights::kMaxLights);
    }

    if (ImGui::CollapsingHeader("全局光照 (SSGI / VXGI)")) {
        const bool deferred = settings.path == RenderPath::DeferredPbr;
        int giMode = static_cast<int>(settings.giMode);
        ImGui::BeginDisabled(!deferred);
        if (ImGui::Combo("全局光照模式", &giMode, "关闭\0屏幕空间 SSGI\0世界空间 VXGI\0")) {
            settings.giMode = static_cast<GiMode>(giMode);
        }
        ImGui::EndDisabled();

        if (settings.giMode == GiMode::Vxgi && deferred) {
            auto& vxgi = settings.vxgi;
            int filter = static_cast<int>(vxgi.filter);
            if (ImGui::Combo("VXGI 过滤模式", &filter, "各向同性 Mip\0各向异性 6 方向 Mip\0")) {
                vxgi.filter = static_cast<VxgiFilter>(filter);
            }
            ImGui::Text("体素纹理显存约 %.2f MiB", voxels.TextureMiB());
            if (const auto& sample = timer.Latest()) {
                ImGui::Text("注入与滤波 %.3f ms  |  锥追踪 %.3f ms", sample->vxgiInject, sample->vxgiTrace);
            }
            ImGui::SliderFloat("VXGI 漫反射强度", &vxgi.diffuse, 0.0F, 2.0F, "%.2f");
            ImGui::SliderFloat("VXGI 镜面锥强度", &vxgi.specular, 0.0F, 1.0F, "%.2f");
            ImGui::SliderFloat("追踪最大距离##vxgi", &vxgi.distance, 0.5F, 8.0F, "%.2f 单位");
            ImGui::SliderFloat("法线起点偏移", &vxgi.normalOffset, 1.5F, 2.0F, "%.2f 体素");
            ImGui::SliderInt("切片高度 Y", &vxgi.slice, 0, 31);
            int sliceSource = static_cast<int>(vxgi.sliceSource);
            if (ImGui::Combo("预览方向", &sliceSource, "共享 Mip 0\0各向同性\0+X\0-X\0+Y\0-Y\0+Z\0-Z\0")) {
                vxgi.sliceSource = static_cast<VxgiSlice>(sliceSource);
            }
            const int firstMip = vxgi.sliceSource >= VxgiSlice::PositiveX ? 1 : 0;
            if (vxgi.sliceSource != VxgiSlice::SharedBase) {
                vxgi.mip = std::clamp(vxgi.mip, firstMip, 5);
                ImGui::SliderInt("Mip 层级##vxgi", &vxgi.mip, firstMip, 5);
            }
            if (voxels.Ready() && (firstMip == 0 || voxels.HasDirectionalMips())) {
                voxels.Preview(vxgi);
                ImGui::TextUnformatted("3D 体素切片预览");
                const float w = std::min(240.0F, ImGui::GetContentRegionAvail().x);
                ImGui::Image(static_cast<ImTextureID>(voxels.SliceTexture()), ImVec2(w, w * 0.5F));
            }
        } else if (settings.giMode == GiMode::Ssgi && deferred) {
            auto& ssgi = settings.ssgi;
            ImGui::SliderInt("每像素射线数", &ssgi.rays, 1, 12, "%d", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("追踪距离##ssgi", &ssgi.distance, 0.5F, 6.0F, "%.2f 单位",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("间接光强度", &ssgi.intensity, 0.0F, 1.75F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("厚度容差##ssgi", &ssgi.thickness, 0.04F, 0.32F, "%.2f 单位",
                               ImGuiSliderFlags_AlwaysClamp);
        } else if (!deferred) {
            ImGui::TextDisabled("全局光照需要延迟 PBR 渲染路径。");
        }
    }

    if (ImGui::CollapsingHeader("次表面散射 (Jimenez SSSS)")) {
        const bool available = settings.path == RenderPath::DeferredPbr && settings.UsesHdr();
        auto& s = settings.ssss;
        ImGui::BeginDisabled(!available);
        ImGui::Checkbox("启用屏幕空间次表面散射 (SSSS)", &s.enabled);
        ImGui::BeginDisabled(!s.enabled && s.debugView == 0);
        ImGui::SliderFloat("散射宽度 (SSS Width)", &s.width, 0.02F, 0.45F, "%.3f 单位",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("表面深度贴合 (Follow Surface)", &s.followSurface, 1.0F, 40.0F, "%.1f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("巨菇散射强度", &s.giantStrength, 0.0F, 1.50F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("怪物皮肤散射强度", &s.monsterStrength, 0.0F, 1.50F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        if (!available) {
            ImGui::TextDisabled("次表面散射需要延迟 PBR + HDR 渲染路径。");
        }
    }

    ImGui::PopItemWidth();
}

// ============================================================================
// Expert Tab 3: 水体与大气
// ============================================================================
void DrawExpertTabEnvironment(RenderSettings& settings, const PbrRenderer& pbr, GLuint cloudShadow,
                              int activeParticles, PortalRenderer* portals) {
    ImGui::PushItemWidth(std::max(94.0F, ImGui::GetContentRegionAvail().x - 170.0F));

    if (ImGui::CollapsingHeader("物理水体与潮汐干湿 (SWE / 曲面细分)", ImGuiTreeNodeFlags_DefaultOpen)) {
        auto& water = settings.water;
        int mode = static_cast<int>(water.mode);
        if (ImGui::Combo("水面模式", &mode, "传统基线 (Legacy)\0浅水流体与曲面细分 (SWE)\0")) {
            water.mode = static_cast<WaterMode>(mode);
        }
        const bool depthShader = water.mode != WaterMode::Legacy;
        const bool sweMode = water.mode == WaterMode::ShallowWaterTess;
        ImGui::BeginDisabled(!depthShader);
        if (sweMode) {
            ImGui::Checkbox("开启高台泉眼 (双泄洪口)", &water.highGroundSpring);
            ImGui::SameLine();
            if (ImGui::SmallButton("重置流体")) {
                ++water.resetFluidEpoch;
            }
            ImGui::Checkbox("动态曲面细分 (LOD)", &water.dynamicTess);
            ImGui::SliderFloat("最大细分级别", &water.maxTessLevel, 2.0F, 16.0F, "%.0f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("重力 / 流速", &water.gravity, 2.0F, 24.0F, "%.1f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("风浪强度", &water.windWaveForce, 0.0F, 3.0F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("阻尼", &water.damping, 0.02F, 1.50F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("涟漪强度", &water.rippleStrength, 0.0F, 3.0F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("落水泡沫增幅", &water.cascadeFoamBoost, 0.0F, 2.5F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("水面高度倍率", &water.visualHeightScale, 0.20F, 1.20F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::Separator();
        }
        ImGui::SliderFloat("折射强度", &water.refractionStrength, 0.00F, 1.50F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("焦散强度", &water.causticsIntensity, 0.00F, 1.20F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("波浪尺度", &water.waveScale, 0.25F, 3.0F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("波速", &water.waveSpeed, 0.0F, 3.0F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("泡沫宽度", &water.foamWidth, 0.02F, 0.80F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("泡沫亮度", &water.foamBrightness, 0.05F, 1.00F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("深水吸收", &water.depthAbsorption, 0.20F, 5.0F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("反射强度", &water.reflectionStrength, 0.0F, 2.0F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::ColorEdit3("浅水颜色", &water.shallowColor.x, ImGuiColorEditFlags_Float);
        ImGui::ColorEdit3("深水颜色", &water.deepColor.x, ImGuiColorEditFlags_Float);
        ImGui::EndDisabled();

        ImGui::SeparatorText("潮汐动态干湿表面");
        const bool pbrReady = settings.path != RenderPath::Legacy;
        auto& t = settings.terrain;
        ImGui::BeginDisabled(!pbrReady);
        ImGui::Checkbox("启用潮汐动态干湿 (Dynamic Wetness)", &t.dynamicWetness);
        ImGui::BeginDisabled(!t.dynamicWetness && !t.viewWetness);
        ImGui::SliderFloat("晒干速率 (Dry Rate)", &t.dryRate, 0.02F, 0.40F, "%.2f /秒",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("湿润压暗强度", &t.wetDarken, 0.00F, 0.75F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("湿润最低粗糙度", &t.wetMinRoughness, 0.05F, 0.35F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
        ImGui::EndDisabled();
    }

    if (ImGui::CollapsingHeader("物理大气散射天空 (Hillaire 2020)")) {
        const bool pbrEnabled = settings.pbr.enabled;
        ImGui::BeginDisabled(!pbrEnabled);
        int skyMode = settings.atmosphere.mode == SkyMode::Hillaire2020 ? 1 : 0;
        if (ImGui::Combo("天空模式", &skyMode, "传统天空 / HDRI\0Hillaire 2020 物理大气\0")) {
            settings.atmosphere.mode = skyMode == 1 ? SkyMode::Hillaire2020 : SkyMode::LegacyHdri;
        }
        const bool physical = settings.atmosphere.mode == SkyMode::Hillaire2020;
        ImGui::BeginDisabled(!physical);
        ImGui::Checkbox("实时联动 IBL (Dynamic IBL)", &settings.atmosphere.dynamicIbl);
        ImGui::Checkbox("太阳色温物理透射", &settings.atmosphere.sunTransmittance);
        ImGui::SliderFloat("太阳仰角##atmoElev", &settings.shadows.elevation, -5.0F, 85.0F, "%.1f 度",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("太阳方位角##atmoAzim", &settings.shadows.azimuth, -180.0F, 180.0F, "%.1f 度",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("瑞利散射倍率 (Rayleigh)", &settings.atmosphere.rayleighScale, 0.20F, 3.00F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("米氏浑浊度 (Mie Turbidity)", &settings.atmosphere.mieTurbidity, 0.20F, 6.00F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("臭氧吸收 (Ozone)", &settings.atmosphere.ozoneScale, 0.0F, 3.00F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("米氏各向异性 (Mie g)", &settings.atmosphere.mieAnisotropy, 0.0F, 0.95F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("太阳盘亮度", &settings.atmosphere.sunDiskIntensity, 0.0F, 60.0F, "%.1f",
                           ImGuiSliderFlags_AlwaysClamp);

        ImGui::SeparatorText("物理大气三张 LUT 实时预览");
        const auto& atmo = pbr.Atmosphere();
        const float avail = std::max(120.0F, ImGui::GetContentRegionAvail().x);
        ImGui::TextDisabled("Transmittance LUT (256x64)");
        ImGui::Image(static_cast<ImTextureID>(atmo.TransmittanceTexture()), {std::min(avail, 256.0F), 52.0F},
                     {0, 1}, {1, 0});
        ImGui::BeginGroup();
        ImGui::TextDisabled("Multi-Scat");
        ImGui::Image(static_cast<ImTextureID>(atmo.MultiScatTexture()), {76.0F, 76.0F}, {0, 1}, {1, 0});
        ImGui::EndGroup();
        ImGui::SameLine();
        ImGui::BeginGroup();
        ImGui::TextDisabled("Sky-View LUT (192x108)");
        ImGui::Image(static_cast<ImTextureID>(atmo.SkyViewTexture()),
                     {std::max(64.0F, std::min(avail - 88.0F, 168.0F)), 76.0F}, {0, 1}, {1, 0});
        ImGui::EndGroup();
        ImGui::EndDisabled();
        ImGui::EndDisabled();
    }

    if (ImGui::CollapsingHeader("3D 体积云、动态云影与体积雾 (Froxel)")) {
        auto& clouds = settings.clouds;
        ImGui::SeparatorText("3D 体积云与动态云影");
        ImGui::Checkbox("启用 3D 体积云", &clouds.enabled);
        ImGui::Checkbox("启用地面与 Froxel 动态云影", &clouds.shadows);
        ImGui::SliderFloat("云层覆盖率 (Coverage)", &clouds.coverage, 0.0F, 1.0F);
        ImGui::SliderFloat("云层密度", &clouds.density, 0.0F, 2.0F);
        ImGui::SliderFloat("风速漂移倍率", &clouds.wind, 0.0F, 4.0F);
        ImGui::SliderFloat("银边散射强度", &clouds.silver, 0.0F, 3.0F);
        ImGui::SliderFloat("云影压暗强度", &clouds.darken, 0.0F, 0.8F);
        if (clouds.shadows && cloudShadow != 0) {
            ImGui::Image(static_cast<ImTextureID>(cloudShadow), {148.0F, 74.0F});
        }

        ImGui::SeparatorText("体积光与 Froxel 3D 体积雾");
        auto& vol = settings.volumetric;
        const bool volAvail = settings.UsesHdr() && settings.path != RenderPath::Legacy;
        ImGui::BeginDisabled(!volAvail);
        int volMode = static_cast<int>(vol.mode);
        if (ImGui::Combo("体积雾模式", &volMode, "关闭\0Froxel 3D 体积雾\0")) {
            vol.mode = static_cast<VolumetricMode>(volMode);
        }
        if (vol.mode == VolumetricMode::Froxel3D) {
            ImGui::Checkbox("启用太阳丁达尔 (CSM)", &vol.sunGodRays);
            ImGui::Checkbox("启用塔灯阴影光柱 (Atlas)", &vol.spotShadowBeams);
            ImGui::Checkbox("启用时域重投影降噪", &vol.temporalReprojection);
            ImGui::SliderFloat("全局雾密度", &vol.froxelDensityScale, 0.0F, 3.00F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::Checkbox("手动覆盖环境雾密度", &vol.overrideEnvDensity);
            if (vol.overrideEnvDensity) {
                ImGui::SliderFloat("手动雾密度", &vol.manualDensity, 0.0F, 2.00F, "%.2f",
                                   ImGuiSliderFlags_AlwaysClamp);
            }
            ImGui::SliderFloat("高度衰减 (Height Falloff)", &vol.heightFalloff, 0.05F, 1.50F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("散射各向异性 (g)", &vol.anisotropy, -0.50F, 0.90F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("体积雾强度", &vol.intensity, 0.0F, 3.00F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("雾噪声强度", &vol.noiseStrength, 0.0F, 1.00F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::BeginDisabled(!vol.temporalReprojection);
            ImGui::SliderFloat("时域混合权重", &vol.temporalWeight, 0.0F, 0.95F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::EndDisabled();
        }
        ImGui::EndDisabled();
    }

    if (ImGui::CollapsingHeader("GPU 天气粒子、传送门与灰蕈材质")) {
        ImGui::SeparatorText("天气粒子系统");
        auto& particles = settings.particles;
        int pMode = static_cast<int>(particles.mode);
        if (ImGui::Combo("粒子模式", &pMode, "传统 CPU 粒子\0GPU 计算粒子\0")) {
            particles.mode = static_cast<ParticleMode>(pMode);
        }
        ImGui::SliderInt("粒子数量", &particles.count,
                         ParticleSettings::kMinCount, ParticleSettings::kMaxCount,
                         "%d", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("粒子尺寸", &particles.size, 0.30F, 2.50F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        const bool gpuParticles = particles.mode == ParticleMode::GpuCompute;
        ImGui::BeginDisabled(!gpuParticles);
        ImGui::SliderFloat("自发光增幅", &particles.emissiveBoost, 0.50F, 4.0F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::Checkbox("启用软粒子 (Soft Particles)", &particles.softParticles);
        ImGui::BeginDisabled(!particles.softParticles);
        ImGui::SliderFloat("柔化深度距离", &particles.softParticleFade, 0.05F, 1.00F, "%.2f 单位",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        ImGui::Text("活跃天气粒子 %d 个", activeParticles);

        ImGui::SeparatorText("实时透视传送门");
        auto& p = settings.portal;
        int portalMode = static_cast<int>(p.mode);
        if (ImGui::Combo("传送门渲染模式", &portalMode, "能量旋涡 (轻量)\0真·门中门实时透视 (Offscreen + 斜裁剪)\0")) {
            p.mode = static_cast<PortalRenderMode>(portalMode);
        }
        ImGui::BeginDisabled(p.mode != PortalRenderMode::TruePerspective);
        ImGui::Checkbox("启用斜近平面裁剪 (Oblique Clip)", &p.obliqueClip);
        ImGui::Checkbox("背面剔除（只刷新朝向相机的门）", &p.cullBackface);
        ImGui::SliderInt("每帧离屏门预算", &p.offscreenBudget, 2, PortalRenderer::kMaxSlots, "%d 扇",
                         ImGuiSliderFlags_AlwaysClamp);
        int resIdx = p.resolution <= 256 ? 0 : 1;
        if (ImGui::Combo("门内分辨率", &resIdx, "256 x 256\0" "512 x 512\0")) {
            p.resolution = resIdx == 0 ? 256 : 512;
        }
        if (portals != nullptr) {
            const int slotCount = portals->SlotCount();
            if (slotCount > 0) {
                p.previewSlot = std::clamp(p.previewSlot, 0, slotCount - 1);
                std::string labels;
                for (int i = 0; i < slotCount; ++i) {
                    labels += "第 " + std::to_string(i / 2 + 1) + " 对 " + ((i % 2) == 0 ? "入口" : "出口");
                    labels.push_back('\0');
                }
                labels.push_back('\0');
                ImGui::Combo("门内离屏纹理预览", &p.previewSlot, labels.c_str());
                const GLuint previewTex = portals->PreviewTexture(p.previewSlot);
                if (previewTex != 0) {
                    const float side = std::min(168.0F, ImGui::GetContentRegionAvail().x);
                    ImGui::Image(static_cast<ImTextureID>(previewTex), {side, side}, {0, 1}, {1, 0});
                }
            } else {
                ImGui::TextDisabled("当前关卡无传送门：离屏纹理数组未分配（0 额外显存）");
            }
        }
        ImGui::EndDisabled();

        ImGui::SeparatorText("灰蕈旧水坝蘑菇参数");
        auto& f = settings.fungi;
        ImGui::SliderFloat("果冻菇次表面透射强度", &f.jellySss, 0.0F, 2.5F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("小蘑菇自发光倍率", &f.emissionScale, 0.0F, 3.0F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::TextDisabled("巨型暖橙伞菇：纯不透明零自发光 PBR (RT2 = 0) + Jimenez SSSS");
    }

    ImGui::PopItemWidth();
}

// ============================================================================
// Expert Tab 4: 时域、特效与性能
// ============================================================================
void DrawExpertTabPostAndPerf(RenderSettings& settings, const RenderPipeline& pipeline, const GpuTimer& timer,
                              int vfxParticles, int vfxEffects, const CinematicCamera& cinematic,
                              CinematicControls& cinematicControls, std::optional<AaMode>& savedAaMode) {
    ImGui::PushItemWidth(std::max(94.0F, ImGui::GetContentRegionAvail().x - 170.0F));

    if (ImGui::CollapsingHeader("抗锯齿、渲染比例与屏幕空间反射 (AA / SSR)", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Checkbox("自动渲染比例 (2.5K / HiDPI)", &settings.autoRenderScale);
        ImGui::BeginDisabled(settings.autoRenderScale);
        ImGui::SliderFloat("渲染比例", &settings.renderScale, 0.50F, 1.00F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
        const auto renderSize = pipeline.Size();
        const auto displaySize = pipeline.DisplaySize();
        ImGui::Text("内部 %d x %d → 显示 %d x %d", renderSize.x, renderSize.y, displaySize.x, displaySize.y);

        int aaMode = static_cast<int>(settings.aaMode);
        if (ImGui::Combo("抗锯齿模式 (AA Mode)", &aaMode, "关闭 (Off)\0FXAA\0时间抗锯齿 (TAA)\0")) {
            savedAaMode.reset();
            settings.aaMode = static_cast<AaMode>(aaMode);
            settings.fxaa.enabled = (settings.aaMode == AaMode::Fxaa);
            if (settings.aaMode != AaMode::Taa) {
                settings.taa.viewVelocity = false;
                settings.taa.viewRejection = false;
            }
        }
        if (settings.aaMode == AaMode::Taa) {
            auto& taa = settings.taa;
            const bool taaReady = settings.path == RenderPath::DeferredPbr && settings.UsesHdr();
            ImGui::BeginDisabled(!taaReady);
            ImGui::SliderFloat("历史混合权重 (Feedback)", &taa.feedback, 0.50F, 0.96F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("方差裁剪系数 (Gamma)", &taa.varianceGamma, 0.50F, 2.20F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("锐化强度 (Sharpness)", &taa.sharpness, 0.00F, 0.45F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::Checkbox("启用 TAA 反应遮罩与揭露剔除", &taa.temporalRejection);
            ImGui::SliderFloat("反应遮罩权重", &taa.reactiveScale, 0.0F, 1.5F, "%.2f");
            ImGui::SliderFloat("遮挡揭露抑制", &taa.disocclusionScale, 0.0F, 1.0F, "%.2f");
            ImGui::EndDisabled();
        } else if (settings.aaMode == AaMode::Fxaa) {
            auto& fxaa = settings.fxaa;
            ImGui::SliderFloat("对比度阈值", &fxaa.contrastThreshold, 0.01F, 0.12F, "%.4f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("相对阈值", &fxaa.relativeThreshold, 0.03F, 0.35F, "%.3f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("亚像素混合", &fxaa.subpixelBlending, 0.0F, 1.0F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
        }

        ImGui::SeparatorText("屏幕空间反射 (SSR)");
        auto& ssr = settings.ssr;
        const bool hdrReady = settings.UsesHdr();
        ImGui::BeginDisabled(!hdrReady || settings.path != RenderPath::DeferredPbr);
        ImGui::Checkbox("开启不透明物体反射", &ssr.opaqueEnabled);
        ImGui::EndDisabled();
        ImGui::BeginDisabled(!hdrReady || settings.water.mode == WaterMode::Legacy);
        ImGui::Checkbox("开启水面反射", &ssr.waterEnabled);
        ImGui::EndDisabled();
        ImGui::BeginDisabled(!hdrReady);
        ImGui::Checkbox("启用 SSR 置信度平滑", &ssr.smoothConfidence);
        ImGui::SliderFloat("SSR 边缘/厚度柔化", &ssr.confidenceSoftness, 0.35F, 1.75F, "%.2f");
        ImGui::SliderInt("最大网格访问数##hizBudget", &ssr.hierarchySteps, 12, 96, "%d",
                         ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("最远距离##ssr", &ssr.maxDistance, 4.0F, 36.0F, "%.1f 单位",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("深度厚度##ssr", &ssr.thickness, 0.05F, 1.20F, "%.2f 单位",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("最大粗糙度##ssr", &ssr.maxRoughness, 0.05F, 0.95F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("SSR 强度", &ssr.intensity, 0.0F, 1.50F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
    }

    if (ImGui::CollapsingHeader("电影后处理 (动态模糊 / DoF / Bloom / 曝光 / 3D LUT)")) {
        const bool deferredHdr = settings.path == RenderPath::DeferredPbr && settings.UsesHdr();
        const bool hdrReady = settings.UsesHdr();

        ImGui::SeparatorText("动态模糊 (McGuire 2012)");
        ImGui::BeginDisabled(!deferredHdr);
        ImGui::Checkbox("启用动态模糊 (Motion Blur)", &settings.motionBlur.enabled);
        ImGui::BeginDisabled(!settings.motionBlur.enabled);
        ImGui::SliderFloat("快门强度", &settings.motionBlur.shutterStrength, 0.0F, 2.0F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderInt("采样数##mb", &settings.motionBlur.sampleCount, 3, 15, "%d",
                         ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("最大模糊半径##mb", &settings.motionBlur.maxBlurPx, 4.0F, 24.0F, "%.0f 像素",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
        ImGui::EndDisabled();

        ImGui::SeparatorText("聚焦移轴景深 (Bokeh DoF)");
        auto& dof = settings.dof;
        const bool dofAvail = hdrReady && settings.path != RenderPath::Legacy;
        ImGui::BeginDisabled(!dofAvail);
        ImGui::Checkbox("开启景深 (DoF)", &dof.enabled);
        int dofMode = static_cast<int>(dof.mode);
        if (ImGui::Combo("对焦模式", &dofMode, "点塔自动对焦\0全景移轴\0手动对焦\0")) {
            dof.mode = static_cast<DofMode>(dofMode);
        }
        ImGui::SliderFloat("光圈", &dof.aperture, 0.10F, 2.50F, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("最大模糊半径##dof", &dof.maxBlurPx, 2.0F, 20.0F, "%.1f 像素",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("合焦范围", &dof.focusRange, 0.5F, 8.0F, "%.1f 单位", ImGuiSliderFlags_AlwaysClamp);
        ImGui::BeginDisabled(dof.mode != DofMode::Manual);
        ImGui::SliderFloat("手动对焦距离", &dof.manualFocusDistance, 3.0F, 40.0F, "%.1f 单位",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
        ImGui::SliderInt("Vogel 采样数", &dof.sampleCount, 8, 32, "%d", ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();

        ImGui::SeparatorText("HDR 泛光 (Bloom)");
        auto& bloom = settings.bloom;
        ImGui::BeginDisabled(!dofAvail);
        ImGui::Checkbox("开启泛光 (Bloom)", &bloom.enabled);
        ImGui::BeginDisabled(!bloom.enabled);
        ImGui::SliderFloat("亮度阈值", &bloom.threshold, 0.0F, 6.0F, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("阈值过渡宽度", &bloom.knee, 0.0F, 2.0F, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("泛光强度", &bloom.intensity, 0.0F, 0.6F, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("滤波半径", &bloom.radius, 0.25F, 3.0F, "%.2f 纹素", ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
        ImGui::EndDisabled();

        ImGui::SeparatorText("曝光、色调映射与 3D LUT 调色");
        ImGui::BeginDisabled(!hdrReady);
        int toneMapping = settings.aces ? 1 : 0;
        if (ImGui::Combo("色调映射", &toneMapping, "关闭\0电影色调 (ACES Filmic)\0")) {
            settings.aces = toneMapping == 1;
        }
        ImGui::SliderFloat("手动曝光", &settings.exposure, 0.10F, 4.0F, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::Checkbox("启用自动曝光 (256-Bin Compute)", &settings.autoExposure.enabled);
        ImGui::BeginDisabled(!settings.autoExposure.enabled);
        ImGui::SliderFloat("曝光补偿 (EV)", &settings.autoExposure.evBias, -2.0F, 2.0F, "%+.2f EV",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("适应速度", &settings.autoExposure.adaptSpeed, 0.3F, 8.0F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("最小曝光", &settings.autoExposure.minExposure, 0.15F, 1.5F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("最大曝光", &settings.autoExposure.maxExposure, 1.0F, 5.0F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        if (settings.autoExposure.maxExposure < settings.autoExposure.minExposure) {
            settings.autoExposure.maxExposure = settings.autoExposure.minExposure;
        }
        ImGui::Text("自适应曝光 %.3f (目标 %.3f · 均亮 %.3f)",
                    pipeline.AdaptedExposure(), pipeline.TargetExposure(), pipeline.AdaptedLuminance());
        ImGui::EndDisabled();
        ImGui::Checkbox("启用 3D LUT 调色", &settings.colorGrading.lutEnabled);
        ImGui::BeginDisabled(!settings.colorGrading.lutEnabled);
        ImGui::SliderFloat("调色强度", &settings.colorGrading.lutStrength, 0.0F, 1.0F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
        ImGui::SliderFloat("暗角强度", &settings.colorGrading.vignetteIntensity, 0.0F, 0.60F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
    }

    if (ImGui::CollapsingHeader("战斗 VFX、WBOIT 冰壳与电影巡游")) {
        auto& vfx = settings.combatVfx;
        ImGui::Checkbox("启用 GPU 战斗 VFX", &vfx.enabled);
        ImGui::Checkbox("启用 WBOIT 顺序无关半透明", &vfx.wboit);
        ImGui::Checkbox("启用折射次表面冰壳", &vfx.refraction);
        ImGui::SliderFloat("VFX 发光强度", &vfx.glow, 0.0F, 3.0F);
        ImGui::SliderFloat("冰壳折射色散强度", &vfx.dispersion, 0.0F, 3.0F);
        ImGui::Text("活跃战斗粒子 %d / 8192，光束与冲击波 %d", vfxParticles, vfxEffects);

        ImGui::Separator();
        if (ImGui::Button(cinematic.Active() ? "停止电影巡游 (F9)##tab" : "一键电影巡游 (F9)##tab")) {
            cinematicControls.toggleRequested = true;
        }
        ImGui::SliderFloat("巡游速度", &cinematicControls.speed, 0.25F, 2.5F, "%.2fx");
        ImGui::Checkbox("暂停时继续巡游##tab", &cinematicControls.continuePaused);
        ImGui::Text("巡游进度 %.1f%%", 100.0F * cinematic.Progress());
    }

    if (ImGui::CollapsingHeader("GPU 性能监控与离屏缓冲预览", ImGuiTreeNodeFlags_DefaultOpen)) {
        const bool renderedOffscreen = settings.UsesHdr();
        const glm::ivec2 extent = pipeline.Size();
        if (renderedOffscreen && extent.x > 0 && extent.y > 0 &&
            pipeline.ColorTexture() && pipeline.DepthPreviewTexture()) {
            ImGui::Text("帧缓冲尺寸 %d x %d 像素", extent.x, extent.y);
            const float available = 0.5F * (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x);
            const float aspect = static_cast<float>(extent.x) / extent.y;
            const float width = std::clamp(155.0F * aspect, 1.0F, std::max(1.0F, available));
            const ImVec2 size{width, width / aspect};
            ImGui::BeginGroup();
            ImGui::TextUnformatted("颜色（线性 HDR）");
            ImGui::Image(static_cast<ImTextureID>(pipeline.ColorTexture()), size, {0, 1}, {1, 0});
            ImGui::EndGroup();
            ImGui::SameLine();
            ImGui::BeginGroup();
            ImGui::TextUnformatted("深度（线性距离）");
            ImGui::Image(static_cast<ImTextureID>(pipeline.DepthPreviewTexture()), size, {0, 1}, {1, 0});
            ImGui::EndGroup();
        } else {
            ImGui::TextDisabled(renderedOffscreen ? "等待离屏缓冲" : "当前为直出模式");
        }

        ImGui::SeparatorText("GPU 分阶段耗时");
        ImGui::Text("帧率 %.1f FPS", ImGui::GetIO().Framerate);
        if (const auto& sample = timer.Latest()) {
            ImGui::Text("%s · %d 盏灯", DisplayPathLabel(sample->path, sample->deferredMode), sample->lightCount);
            if (sample->shadowLayers > 0) {
                ImGui::TextDisabled("方向光阴影层数 %d", sample->shadowLayers);
            } else {
                ImGui::TextDisabled("方向光阴影已关闭");
            }
            if (ImGui::SmallButton("复制性能数据 (CSV)##copyGpuCsv")) {
                CopyGpuCsvToClipboard(timer);
            }
            if (ImGui::BeginTable("gpuPassTimings", 2, ImGuiTableFlags_RowBg)) {
                ImGui::TableSetupColumn("渲染阶段", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("耗时 (ms)", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 6.0F);
                ImGui::TableHeadersRow();
                const auto row = [](const char* label, double milliseconds, bool measured = true) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(label);
                    ImGui::TableNextColumn();
                    if (measured) {
                        ImGui::Text("%.3f", milliseconds);
                    } else {
                        ImGui::TextDisabled("未执行");
                    }
                };
                row("物理大气 (Atmosphere)", sample->atmosphere);
                row("GPU 视锥剔除 (GpuCull)", sample->gpuCull);
                row("方向光阴影", sample->shadow, sample->shadowLayers > 0);
                row("聚光灯阴影", sample->spotShadow);
                row("实时传送门 (PortalPass)", sample->portal);
                if (sample->path == RenderPath::DeferredPbr) {
                    row("几何缓冲", sample->opaque);
                    row("Hi-Z 深度金字塔 (HiZBuild)", sample->hizBuild);
                    row("延迟贴花 (DecalPass)", sample->decal);
                    row("瓦片光源裁剪", sample->tileCull);
                    row("延迟光照", sample->deferredLight);
                    row("次表面散射 (SsssPass)", sample->ssss);
                } else {
                    row("不透明物体", sample->opaque);
                }
                row("天空盒", sample->skybox);
                row("屏幕空间反射 (SSR)", sample->ssr);
                row("全局光照 (SSGI)", sample->ssgi);
                row("体素注入与滤波 (VXGI)", sample->vxgiInject);
                row("体素锥追踪 (VXGI)", sample->vxgiTrace);
                row("体积云与云影 (CloudPass)", sample->clouds);
                row("云影投影", sample->cloudShadow);
                row("浅水流体模拟 (SWE)", sample->fluidSim);
                row("水面", sample->water);
                row("战斗特效计算 (VFX)", sample->vfxCompute);
                row("冰壳与战斗半透明 (WBOIT)", sample->wboit);
                row("半透明物体", sample->transparent);
                row("粒子计算", sample->particleCompute);
                row("粒子绘制", sample->particleDraw);
                row("体积光与体积雾", sample->volumetric);
                row("移轴景深 (DoF)", sample->dof);
                row("时间抗锯齿 (TAA)", sample->taa);
                row("动态模糊 (Motion Blur)", sample->motionBlur);
                row("自动曝光 (Auto Exposure)", sample->autoExposure);
                row("环境光遮蔽 (SSAO)", sample->ssao);
                row("泛光 (Bloom)", sample->bloom);
                row("画面输出", sample->present, sample->offscreen);
                row("抗锯齿 (FXAA)", sample->fxaa);
                row("覆盖物与界面 (HUD)", sample->overlay);
                row("GPU 总耗时", sample->total);
                ImGui::EndTable();
            }
        } else {
            ImGui::TextDisabled("等待 GPU 计时结果");
        }
    }

    ImGui::PopItemWidth();
}

void DrawCalibrationWindow(GLuint texture) {
    const auto display = ImGui::GetIO().DisplaySize;
    const float initialSide = std::clamp(std::min(display.x - 24.0F, display.y * 0.70F), 160.0F, 520.0F);
    const float initialX = std::clamp(display.x - initialSide - 12.0F, 12.0F, 474.0F);
    ImGui::SetNextWindowPos({initialX, 66}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize({initialSide, initialSide}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin("PBR 校准球阵###PbrCalibration")) {
        ImGui::TextUnformatted("粗糙度从左到右 0.05 至 1.0");
        ImGui::TextUnformatted("金属度从下到上 0.0 至 1.0");
        const auto available = ImGui::GetContentRegionAvail();
        const float side = std::max(1.0F, std::min(available.x, available.y));
        ImGui::Image(static_cast<ImTextureID>(texture), {side, side}, {0, 1}, {1, 0});
    }
    ImGui::End();
}

} // namespace

RenderDebugPanel::RenderDebugPanel(GLFWwindow* window) : m_window(window) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    LoadDebugFont(io);
    UiTheme::ApplyTacticalTheme(false);
    if (!ImGui_ImplGlfw_InitForOpenGL(window, true)) {
        ImGui::DestroyContext();
        throw std::runtime_error("Could not initialize the Dear ImGui GLFW backend.");
    }
    if (!ImGui_ImplOpenGL3_Init("#version 450 core")) {
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
        throw std::runtime_error("Could not initialize the Dear ImGui OpenGL backend.");
    }
}

RenderDebugPanel::~RenderDebugPanel() {
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
}

void RenderDebugPanel::BeginFrame() {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();

    // High-DPI & 2.5K adaptive font sizing: ~20.5-21px on 2560x1494, compact on 640x360.
    int winW = 1280;
    int winH = 720;
    float contentScaleX = 1.0F;
    float contentScaleY = 1.0F;
    if (m_window) {
        glfwGetWindowSize(m_window, &winW, &winH);
        glfwGetWindowContentScale(m_window, &contentScaleX, &contentScaleY);
    }
    const float dpiScale = std::max(1.0F, std::max(contentScaleX, contentScaleY));
    float basePx = 16.5F;
    if (winH < 500 || winW < 780) {
        basePx = std::clamp(static_cast<float>(winH) / 29.0F, 12.0F, 14.5F);
    } else {
        const float resPx = std::clamp(16.5F + (static_cast<float>(winH) - 720.0F) * (8.0F / 720.0F), 16.5F, 24.5F);
        const float dpiPx = std::clamp(16.0F * dpiScale, 16.5F, 21.0F);
        basePx = std::max(resPx, dpiPx);
    }
    const float userScale = kUiScalePresets[std::clamp(m_uiScaleIndex, 0, 3)];
    const bool wantCompact = (winW < 840 || winH < 520);
    if (wantCompact != m_compactTheme) {
        m_compactTheme = wantCompact;
        UiTheme::ApplyTacticalTheme(m_compactTheme);
    }
    ImGui::GetIO().FontGlobalScale = std::clamp((basePx * userScale) / kBakedFontPx, 0.52F, 1.35F);

    ImGui::NewFrame();
}

bool RenderDebugPanel::CapturesMouse() const {
    return ((m_visible && !m_suppressed) || m_editorActive || (m_playtestActive && !m_suppressed)) &&
           ImGui::GetIO().WantCaptureMouse;
}

bool RenderDebugPanel::WantsTextInput() const {
    return ImGui::GetIO().WantTextInput;
}

bool RenderDebugPanel::CapturesKeyboard() const {
    return ((m_visible && !m_suppressed) || m_editorActive || (m_playtestActive && !m_suppressed)) &&
           ImGui::GetIO().WantCaptureKeyboard;
}

const char* RenderDebugPanel::ApplyPhotoControls(RenderSettings& frame, bool hasWater) {
    if (!kPhotoEffects[m_photoEffect].Available(frame)) m_photoEffect = 0;
    const auto& effect = kPhotoEffects[m_photoEffect];
    const auto current = m_photoView < 0 ? DetectDebugView(frame) : kPhotoViews[m_photoView];
    auto savedAaMode = m_savedAaMode;
    const auto& io = ImGui::GetIO();
    if (!io.WantTextInput && !io.KeyCtrl && !io.KeyAlt && !io.KeySuper) {
        const int step = static_cast<int>(ImGui::IsKeyPressed(ImGuiKey_RightBracket, false)) -
                         static_cast<int>(ImGui::IsKeyPressed(ImGuiKey_LeftBracket, false));
        if (ImGui::IsKeyPressed(ImGuiKey_B, false)) {
            if (current == DebugViewId::FinalLit) {
                m_photoEnhanced = !m_photoEnhanced.value_or(effect.active(frame));
            }
            m_photoView = 0;
        } else if (step != 0) {
            m_photoView = StepPhotoView(current, step, frame, hasWater);
        }
    }
    if (m_photoView < 0) return DebugViewLabel(current);

    // Start each diagnostic from the original controls. For example, a velocity
    // view must not inherit AA or GI changes from a previous diagnostic.
    const auto view = kPhotoViews[m_photoView];
    ApplyDebugView(frame, view, savedAaMode);
    if (view == DebugViewId::CsmCascades) {
        frame.shadows.enabled = true;
        frame.shadows.cascaded = true;
    }
    if (view == DebugViewId::FinalLit && m_photoEnhanced.has_value()) {
        effect.apply(frame, *m_photoEnhanced);
        return *m_photoEnhanced ? effect.enhanced : effect.baseline;
    }
    return DebugViewLabel(view);
}

void RenderDebugPanel::Draw(RenderSettings& settings, const RenderPipeline& pipeline, const GpuTimer& timer,
                            const ShadowMap& shadowMap, const SpotShadowAtlas& spotShadows,
                            const PbrRenderer& pbr, int activeLights, int activeParticles, int activeDecals,
                            const GpuDrivenStats& gpuStats, const HiZPyramid* hiz, const Vxgi& voxels, GLuint cloudShadow,
                            int activeLtcLights, int vfxParticles, int vfxEffects, const CinematicCamera& cinematic,
                            CinematicControls& cinematicControls, const std::vector<LevelFile>& levels, std::string_view activeKey,
                            const char* activeName, std::optional<std::size_t>& requestedLevel, bool& editorToggle,
                            PortalRenderer* portals,
                            const char* reloadError, float errorOpacity,
                            const glm::mat4* cameraView, float gizmoLeftOffset,
                            bool* returnToEditor, const char* toastText, float toastOpacity, bool toastIsError,
                            float editorGizmoBottomMargin) {
    const auto display = ImGui::GetIO().DisplaySize;
    if (!m_editorActive && !m_suppressed) {
        ImGui::SetNextWindowPos({12.0F, 10.0F});
        if (ImGui::Begin("##LevelHud", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                         ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings)) {
            ImGui::TextUnformatted(activeName);
        }
        ImGui::End();
    }
    if (!m_suppressed && cameraView && (m_editorActive || m_showOrientationGizmo)) {
        const float bottomMargin = m_editorActive ? editorGizmoBottomMargin
                                                  : std::clamp(display.y * 0.22F, 110.0F, 210.0F);
        UiTheme::DrawOrientationGizmo(*cameraView, display, gizmoLeftOffset, bottomMargin);
    }

    if (m_playtestActive && !m_editorActive && !m_suppressed && returnToEditor) {
        ImGui::SetNextWindowPos({display.x - 12.0F, 10.0F}, ImGuiCond_Always, {1.0F, 0.0F});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {10.0F, 6.0F});
        if (ImGui::Begin("##PlaytestReturnBar", nullptr,
                         ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoFocusOnAppearing)) {
            ImGui::TextColored(UiTheme::kAccentCyan, "试玩中");
            ImGui::SameLine();
            UiTheme::PushAmberButton();
            if (ImGui::Button("■ 返回编辑 (F3)")) {
                *returnToEditor = true;
            }
            UiTheme::PopAccentButton();
        }
        ImGui::End();
        ImGui::PopStyleVar();
    }

    if (m_visible && !m_suppressed && !m_editorActive) {
        if (m_lastDisplaySize.x != display.x || m_lastDisplaySize.y != display.y) {
            m_lastDisplaySize = {display.x, display.y};
            m_layoutModeChanged = true;
        }
        const float scaleFactor = std::max(1.0F, ImGui::GetFontSize() / 16.0F);
        const float maxHeight = std::clamp(display.y - 72.0F, 150.0F, std::max(780.0F, display.y - 96.0F));
        const float maxWidth = std::clamp(display.x - 24.0F, 300.0F, std::min(1080.0F, display.x - 24.0F));
        ImGui::SetNextWindowPos({12, 64}, ImGuiCond_FirstUseEver);
        if (m_layoutModeChanged) {
            const float targetW = (m_expertMode ? 550.0F : 530.0F) * scaleFactor;
            const float targetH = (m_expertMode ? 790.0F : 590.0F) * scaleFactor;
            ImGui::SetNextWindowSize({std::min(targetW, maxWidth), std::min(targetH, maxHeight)}, ImGuiCond_Always);
            m_layoutModeChanged = false;
        }
        ImGui::SetNextWindowSizeConstraints({std::min(300.0F, maxWidth), 150.0F}, {maxWidth, maxHeight});
        m_expanded = ImGui::Begin("渲染调试台 (F1)###RenderingDebug");
        if (m_expanded) {
            if (DrawTopHeader(settings, timer, cinematic, cinematicControls, levels, activeKey, activeName,
                              requestedLevel, editorToggle, m_savedAaMode, m_expertMode,
                              m_uiScaleIndex, m_showOrientationGizmo)) {
                m_layoutModeChanged = true;
            }
            DrawPhotoControls(settings, m_photoEffect);
            DrawUnifiedDebugViewCombo(settings, m_savedAaMode);
            ImGui::TextWrapped("B 切换效果或返回正常画面    [ ] 切换视图    H 退出并还原");
            if (!m_expertMode) {
                DrawShowcaseMode(settings, timer, cinematicControls, m_savedAaMode);
            } else {
                ImGui::Separator();
                if (ImGui::BeginTabBar("ExpertSubsystemTabs")) {
                    if (ImGui::BeginTabItem("几何与裁剪")) {
                        DrawExpertTabGeometry(settings, gpuStats, hiz, activeDecals);
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem("光照与阴影")) {
                        DrawExpertTabLighting(settings, pipeline, timer, shadowMap, spotShadows, pbr, voxels,
                                              activeLights, activeLtcLights, m_previewMode);
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem("水体与大气")) {
                        DrawExpertTabEnvironment(settings, pbr, cloudShadow, activeParticles, portals);
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem("时域、特效与性能")) {
                        DrawExpertTabPostAndPerf(settings, pipeline, timer, vfxParticles, vfxEffects,
                                                 cinematic, cinematicControls, m_savedAaMode);
                        ImGui::EndTabItem();
                    }
                    ImGui::EndTabBar();
                }
            }
        }
        ImGui::End();
        if (m_expanded && settings.pbr.calibration && pbr.CalibrationTexture() != 0) {
            DrawCalibrationWindow(pbr.CalibrationTexture());
        }
    }
    if (m_editorActive && m_visible && !m_suppressed) {
        ImGui::SetNextWindowPos({display.x * 0.5F, 58.0F}, ImGuiCond_FirstUseEver, {0.5F, 0.0F});
        if (ImGui::Begin("编辑预览调试 (F1)", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            constexpr DebugViewOption views[]{
                {DebugViewId::FinalLit, nullptr, "正常"},
                {DebugViewId::CsmCascades, nullptr, "CSM"},
                {DebugViewId::ContactShadow, nullptr, "接触阴影"},
                {DebugViewId::TerrainWetness, nullptr, "湿润度"},
                {DebugViewId::Albedo, nullptr, "Albedo"},
                {DebugViewId::GiOnly, nullptr, "VXGI / SSGI"},
            };
            const auto current = DetectDebugView(settings);
            for (const auto& view : views) {
                if (&view != views) ImGui::SameLine();
                if (view.id == current) UiTheme::PushCyanActiveButton();
                if (ImGui::Button(view.label)) ApplyDebugView(settings, view.id, m_savedAaMode);
                if (view.id == current) UiTheme::PopAccentButton();
            }
        }
        ImGui::End();
    }
    if (!m_suppressed && toastText && toastText[0] != '\0' && toastOpacity > 0.0F) {
        const float alpha = std::clamp(toastOpacity, 0.0F, 1.0F);
        const auto textSize = ImGui::CalcTextSize(toastText);
        const float padX = 14.0F;
        const float padY = 8.0F;
        const ImVec2 p{
            std::max(12.0F, display.x - textSize.x - padX * 2.0F - 16.0F),
            std::max(12.0F, display.y - textSize.y - padY * 2.0F - 16.0F)};
        auto* overlay = ImGui::GetForegroundDrawList();
        const ImVec4 bg = toastIsError ? ImVec4{0.58F, 0.14F, 0.16F, 0.94F * alpha}
                                       : ImVec4{0.10F, 0.36F, 0.24F, 0.94F * alpha};
        const ImVec4 bd = toastIsError ? ImVec4{0.94F, 0.35F, 0.35F, alpha}
                                       : ImVec4{0.27F, 0.84F, 0.53F, alpha};
        overlay->AddRectFilled(p, {p.x + textSize.x + padX * 2.0F, p.y + textSize.y + padY * 2.0F},
                               ImGui::ColorConvertFloat4ToU32(bg), 6.0F);
        overlay->AddRect(p, {p.x + textSize.x + padX * 2.0F, p.y + textSize.y + padY * 2.0F},
                         ImGui::ColorConvertFloat4ToU32(bd), 6.0F, 0, 1.5F);
        overlay->AddText({p.x + padX, p.y + padY},
                         ImGui::ColorConvertFloat4ToU32({0.95F, 0.98F, 0.96F, alpha}), toastText);
    }
    if (!m_suppressed && reloadError && errorOpacity > 0.0F) {
        const auto textSize = ImGui::CalcTextSize(reloadError);
        const ImVec2 p{std::max(8.0F, display.x - textSize.x - 28.0F), 12.0F};
        auto* overlay = ImGui::GetForegroundDrawList();
        const auto tint = [errorOpacity](float r, float g, float b) {
            return ImGui::ColorConvertFloat4ToU32({r, g, b, errorOpacity});
        };
        overlay->AddRectFilled(p, {p.x + textSize.x + 16.0F, p.y + textSize.y + 12.0F}, tint(.62F, .10F, .14F), 6.0F);
        overlay->AddText({p.x + 8.0F, p.y + 6.0F}, tint(1.0F, .93F, .93F), reloadError);
    }
    EndFrame();
}

void RenderDebugPanel::EndFrame() {
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}
