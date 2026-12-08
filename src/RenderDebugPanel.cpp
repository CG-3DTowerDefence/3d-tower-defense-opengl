#include "RenderDebugPanel.h"
#include "HiZPyramid.h"
#include "PbrRenderer.h"
#include "SpotShadowAtlas.h"

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <cstdio>
#include <stdexcept>

namespace {

void LoadDebugFont(ImGuiIO& io) {
    constexpr float fontSize = 16.0F;
    ImFontConfig config;
    config.Flags |= ImFontFlags_NoLoadError;
    const ImWchar* ranges = io.Fonts->GetGlyphRangesChineseSimplifiedCommon();
    for (const char* path : {"C:/Windows/Fonts/msyh.ttc", "C:/Windows/Fonts/msyh.ttf",
                            "C:/Windows/Fonts/simhei.ttf", "C:/Windows/Fonts/Deng.ttf"}) {
        if (ImFont* font = io.Fonts->AddFontFromFileTTF(path, fontSize, &config, ranges)) {
            io.FontDefault = font;
            return;
        }
    }
    config.SizePixels = fontSize;
    io.FontDefault = io.Fonts->AddFontDefault(&config);
}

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

void DrawShadowControls(ShadowSettings& settings, const ShadowMap& shadowMap, int& previewMode) {
    if (!ImGui::CollapsingHeader("阴影 (CSM / PCSS)")) {
        return;
    }
    ImGui::PushItemWidth(std::max(95.0F, ImGui::GetContentRegionAvail().x - 144.0F));
    const bool renderedShadows = settings.enabled;
    ImGui::Checkbox("开启方向光阴影", &settings.enabled);
    int mode = settings.cascaded ? 1 : 0;
    if (ImGui::Combo("阴影模式", &mode, "单张阴影 (2A)\0四级阴影 (CSM)\0")) {
        settings.cascaded = mode == 1;
    }
    int resIdx = settings.resolution <= 1024 ? 0 : 1;
    if (ImGui::Combo("阴影分辨率", &resIdx, "1024x1024\0" "2048x2048\0")) {
        settings.resolution = resIdx == 0 ? 1024 : 2048;
    }

    if (ImGui::BeginTabBar("Shadow debug tabs")) {
        if (ImGui::BeginTabItem("光照与滤波")) {
            ImGui::SliderFloat("光源方位角", &settings.azimuth, -180.0F, 180.0F, "%.1f 度",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("光源仰角", &settings.elevation, -5.0F, 85.0F, "%.1f 度",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("常量偏移", &settings.bias, 0.0F, 0.003F, "%.5f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("斜率偏移", &settings.slopeBias, 0.0F, 0.006F, "%.5f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::Combo("滤波模式", &settings.pcfMode, "硬阴影\0PCF 3x3\0PCF 5x5\0PCSS\0");
            if (settings.pcfMode == 3) {
                ImGui::SliderFloat("光源尺寸", &settings.lightSize, 0.005F, 0.30F, "%.3f",
                                   ImGuiSliderFlags_AlwaysClamp);
                ImGui::SliderFloat("最大滤波半径", &settings.maxFilterRadius, 0.04F, 1.20F, "%.2f 单位",
                                   ImGuiSliderFlags_AlwaysClamp);
                if (settings.cascaded) {
                    ImGui::Checkbox("各级采用不同滤波", &settings.tieredFilter);
                    ImGui::BeginDisabled(!settings.tieredFilter);
                    int tierIdx = settings.pcssMaxCascade == 0 ? 0 : (settings.pcssMaxCascade == 1 ? 1 : 2);
                    if (ImGui::Combo("PCSS 覆盖级数", &tierIdx, "仅第 0 层\0第 0 至 1 层\0全部四层\0")) {
                        settings.pcssMaxCascade = tierIdx == 0 ? 0 : (tierIdx == 1 ? 1 : 3);
                    }
                    ImGui::EndDisabled();
                }
            } else if (settings.pcfMode != 0) {
                if (settings.cascaded) {
                    ImGui::SliderFloat("PCF 半径##worldPcfRadius", &settings.worldPcfRadius, 0.002F, 0.10F, "%.3f 单位",
                                       ImGuiSliderFlags_AlwaysClamp);
                } else {
                    ImGui::SliderFloat("PCF 半径##texelPcfRadius", &settings.pcfRadius, 0.25F, 4.0F, "%.2f 纹素",
                                       ImGuiSliderFlags_AlwaysClamp);
                }
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("级联")) {
            ImGui::BeginDisabled(!settings.cascaded);
            auto& cascades = settings.cascades;
            ImGui::SliderFloat("级联分割权重", &cascades.lambda, 0.0F, 1.0F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("阴影最远距离", &cascades.maxDistance, 12.0F, 64.0F, "%.1f 单位",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::Checkbox("稳定阴影（包围球、纹素对齐）", &cascades.stabilize);
            ImGui::Checkbox("混合级联交界", &cascades.blend);
            ImGui::Checkbox("显示级联分区", &cascades.visualize);
            ImGui::EndDisabled();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("深度预览")) {
            DrawShadowPreview(shadowMap, renderedShadows, previewMode);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::PopItemWidth();
}

void DrawPbrControls(PbrSettings& settings, const IblEnvironment& ibl) {
    if (!ImGui::CollapsingHeader("基于物理渲染 (PBR & IBL)")) {
        return;
    }
    ImGui::PushItemWidth(std::max(95.0F, ImGui::GetContentRegionAvail().x - 158.0F));
    ImGui::Checkbox("开启 IBL 漫反射", &settings.diffuse);
    ImGui::Checkbox("开启 IBL 镜面反射", &settings.specular);
    ImGui::Checkbox("显示天空盒", &settings.skybox);
    ImGui::Checkbox("显示 PBR 校准球阵", &settings.calibration);
    ImGui::SliderFloat("太阳光强度", &settings.sunIntensity, 0.0F, 8.0F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("IBL 强度", &settings.iblIntensity, 0.0F, 3.0F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("法线贴图强度", &settings.normalStrength, 0.0F, 2.0F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::Combo("材质调试视图", &settings.debugView,
                 "最终画面\0基础色\0世界空间法线\0金属度\0粗糙度\0环境光遮蔽 (AO)\0自发光\0");
    ImGui::Text("环境光来源：%s", ibl.ExternalHdr() ? "HDR 文件" : "程序生成的 HDR 天空");
    if (const auto elapsed = ibl.PrecomputeMilliseconds()) {
        ImGui::Text("IBL 预计算耗时 %.1f ms", *elapsed);
    } else {
        ImGui::TextDisabled("等待 IBL 的 GPU 计时结果");
    }
    ImGui::TextUnformatted("BRDF 积分查找表（红/绿）");
    ImGui::Image(static_cast<ImTextureID>(ibl.BrdfTexture()), {136, 136}, {0, 1}, {1, 0});
    ImGui::PopItemWidth();
}

const char* CsvPathLabel(RenderPath path, DeferredMode mode) {
    switch (path) {
        case RenderPath::ForwardPbr: return "Forward PBR";
        case RenderPath::DeferredPbr:
            return mode == DeferredMode::Tiled ? "Deferred Tiled (4B)" : "Deferred Fullscreen (4A)";
        default: return "Legacy";
    }
}

const char* DisplayPathLabel(RenderPath path, DeferredMode mode) {
    switch (path) {
        case RenderPath::ForwardPbr: return "前向 PBR";
        case RenderPath::DeferredPbr:
            return mode == DeferredMode::Tiled ? "瓦片延迟渲染 (4B)" : "全屏延迟渲染 (4A)";
        default: return "传统基线 (Legacy)";
    }
}

void DrawDeferredControls(RenderSettings& settings, int activeLights, glm::ivec2 tiles) {
    if (!ImGui::CollapsingHeader("延迟渲染与瓦片裁剪 (Deferred & Tiled)")) {
        return;
    }
    ImGui::PushItemWidth(std::max(94.0F, ImGui::GetContentRegionAvail().x - 173.0F));
    int path = static_cast<int>(settings.path);
    if (ImGui::Combo("渲染路径", &path, "传统基线 (Legacy)\0前向 PBR\0延迟 PBR\0")) {
        settings.path = static_cast<RenderPath>(path);
    }
    ImGui::BeginDisabled(settings.path != RenderPath::DeferredPbr);
    int mode = static_cast<int>(settings.deferredMode);
    if (ImGui::Combo("延迟渲染模式", &mode, "全屏遍历 (4A)\0瓦片裁剪 (4B)\0")) {
        settings.deferredMode = static_cast<DeferredMode>(mode);
    }
    ImGui::EndDisabled();
    auto& lights = settings.lights;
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
    ImGui::BeginDisabled(settings.path != RenderPath::DeferredPbr);
    ImGui::Combo("G-Buffer 视图", &settings.gbufferView,
                 "最终画面\0基础色\0世界空间法线\0金属度\0粗糙度\0环境光遮蔽 (AO)\0自发光\0几何缓冲深度\0");
    ImGui::Checkbox("显示瓦片光源热力图", &settings.tileHeatmap);
    ImGui::BeginDisabled(!settings.tileHeatmap);
    ImGui::SliderFloat("热力图不透明度", &settings.heatmapOpacity, 0.0F, 1.0F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
    ImGui::Text("%d x %d 个瓦片（每块 %d x %d 像素）", tiles.x, tiles.y,
                TileLights::kTileSize, TileLights::kTileSize);
    ImGui::EndDisabled();
    ImGui::PopItemWidth();
}

void DrawPostControls(RenderSettings& settings, const RenderPipeline& pipeline) {
    if (!ImGui::CollapsingHeader("后处理与环境光遮蔽 (SSAO)")) {
        return;
    }
    ImGui::PushItemWidth(std::max(94.0F, ImGui::GetContentRegionAvail().x - 152.0F));
    if (ImGui::BeginTabBar("Post effect controls")) {
        if (ImGui::BeginTabItem("泛光 (Bloom)")) {
            auto& bloom = settings.bloom;
            const bool available = settings.path != RenderPath::Legacy && settings.UsesHdr();
            ImGui::BeginDisabled(!available);
            ImGui::Checkbox("开启泛光", &bloom.enabled);
            ImGui::BeginDisabled(!bloom.enabled);
            ImGui::Checkbox("仅查看泛光", &bloom.only);
            ImGui::SliderFloat("亮度阈值", &bloom.threshold, 0.0F, 6.0F, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("阈值过渡宽度", &bloom.knee, 0.0F, 2.0F, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("泛光强度", &bloom.intensity, 0.0F, 0.6F, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("滤波半径", &bloom.radius, 0.25F, 3.0F, "%.2f 纹素",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::EndDisabled();
            ImGui::EndDisabled();
            if (!available) {
                ImGui::TextDisabled("泛光需要 HDR 和 PBR 渲染。");
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("环境光遮蔽 (SSAO)")) {
            auto& ao = settings.ssao;
            const bool available = settings.path == RenderPath::DeferredPbr;
            ImGui::BeginDisabled(!available);
            ImGui::Checkbox("开启 SSAO", &ao.enabled);
            int view = static_cast<int>(ao.view);
            if (ImGui::Combo("遮蔽调试视图", &view, "最终画面\0原始遮蔽\0双边滤波后\0")) {
                ao.view = static_cast<SsaoView>(view);
            }
            ImGui::SliderFloat("采样半径", &ao.radius, 0.15F, 2.0F, "%.2f 单位",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("遮蔽偏移", &ao.bias, 0.0F, 0.18F, "%.3f 单位", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("遮蔽指数", &ao.power, 0.5F, 4.0F, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::EndDisabled();
            if (!available) {
                ImGui::TextDisabled("SSAO 需要延迟渲染的几何缓冲。");
            } else if ((ao.enabled || ao.view != SsaoView::Final) && pipeline.SsaoPreviewTexture(true)) {
                const auto extent = pipeline.Size();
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
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::PopItemWidth();
}

void DrawWaterAndParticlesControls(RenderSettings& settings, int activeParticles) {
    if (!ImGui::CollapsingHeader("浅水流体与曲面细分 (SWE)")) {
        return;
    }
    ImGui::PushItemWidth(std::max(94.0F, ImGui::GetContentRegionAvail().x - 160.0F));
    if (ImGui::BeginTabBar("Water and particle controls")) {
        if (ImGui::BeginTabItem("水面")) {
            auto& water = settings.water;
            int mode = static_cast<int>(water.mode);
            if (ImGui::Combo("水面模式", &mode, "传统基线 (Legacy)\0深度水面 (5B)\0浅水流体与细分 (SWE)\0")) {
                water.mode = static_cast<WaterMode>(mode);
            }
            const bool depthShader = water.mode != WaterMode::Legacy;
            const bool sweMode = water.mode == WaterMode::ShallowWaterTess;
            ImGui::BeginDisabled(!depthShader);
            if (sweMode) {
                ImGui::Checkbox("开启高台泉眼", &water.highGroundSpring);
                if (ImGui::SmallButton("重置流体")) {
                    ++water.resetFluidEpoch;
                }
                ImGui::Combo("流体调试视图", &water.fluidDebugView,
                             "最终画面\0水深 (h)\0速度场 (u, v)\0湍流泡沫\0");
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
            ImGui::Checkbox("查看水深", &water.viewDepth);
            ImGui::EndDisabled();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("GPU 粒子")) {
            auto& particles = settings.particles;
            int mode = static_cast<int>(particles.mode);
            if (ImGui::Combo("粒子模式", &mode, "传统 CPU 粒子\0GPU 计算粒子\0")) {
                particles.mode = static_cast<ParticleMode>(mode);
            }
            ImGui::SliderInt("粒子数量", &particles.count,
                             ParticleSettings::kMinCount, ParticleSettings::kMaxCount,
                             "%d", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("粒子尺寸", &particles.size, 0.30F, 2.50F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::BeginDisabled(particles.mode != ParticleMode::GpuCompute);
            ImGui::SliderFloat("自发光增幅", &particles.emissiveBoost, 0.50F, 4.0F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::EndDisabled();
            ImGui::Text("活跃粒子 %d 个", activeParticles);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::PopItemWidth();
}

void DrawPresetBar(RenderSettings& settings) {
    const auto* rendererStr = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    const auto* vendorStr = reinterpret_cast<const char*>(glGetString(GL_VENDOR));
    ImGui::TextWrapped("显卡：%s", rendererStr ? rendererStr : "未知");
    ImGui::TextDisabled("厂商：%s", vendorStr ? vendorStr : "未知");
    ImGui::SeparatorText("画质预设");
    const QualityPreset current = DetectQualityPreset(settings);
    int presetIdx = static_cast<int>(current);
    ImGui::PushItemWidth(std::max(120.0F, ImGui::GetContentRegionAvail().x - 108.0F));
    if (ImGui::Combo("当前预设", &presetIdx,
                     "传统基线 (Legacy)\0高画质性能 (High)\0极致展示 (Ultra)\0自定义\0")) {
        ApplyQualityPreset(settings, static_cast<QualityPreset>(presetIdx));
    }
    ImGui::PopItemWidth();
    constexpr const char* labels[]{"传统基线 (Legacy)", "高画质性能 (High)", "极致展示 (Ultra)"};
    const auto& style = ImGui::GetStyle();
    const float width = ImGui::GetContentRegionAvail().x;
    float rowWidth = 0.0F;
    for (int i = 0; i < IM_ARRAYSIZE(labels); ++i) {
        const float buttonWidth = ImGui::CalcTextSize(labels[i]).x + 2.0F * style.FramePadding.x;
        if (rowWidth > 0.0F && rowWidth + style.ItemSpacing.x + buttonWidth <= width) {
            ImGui::SameLine();
            rowWidth += style.ItemSpacing.x + buttonWidth;
        } else {
            rowWidth = buttonWidth;
        }
        if (ImGui::SmallButton(labels[i])) {
            ApplyQualityPreset(settings, static_cast<QualityPreset>(i));
        }
    }
}

void DrawAntiAliasingControls(RenderSettings& settings, const RenderPipeline& pipeline) {
    if (!ImGui::CollapsingHeader("抗锯齿与渲染比例 (FXAA / TAA)")) {
        return;
    }
    ImGui::PushItemWidth(std::max(94.0F, ImGui::GetContentRegionAvail().x - 160.0F));
    ImGui::Checkbox("自动渲染比例 (2.5K / HiDPI)", &settings.autoRenderScale);
    ImGui::BeginDisabled(settings.autoRenderScale);
    ImGui::SliderFloat("渲染比例", &settings.renderScale, 0.50F, 1.00F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
    const auto renderSize = pipeline.Size();
    const auto displaySize = pipeline.DisplaySize();
    ImGui::Text("内部 %d x %d → 显示 %d x %d", renderSize.x, renderSize.y, displaySize.x, displaySize.y);
    ImGui::Separator();

    int aaMode = static_cast<int>(settings.aaMode);
    if (ImGui::Combo("抗锯齿模式 (AA Mode)", &aaMode, "关闭 (Off)\0FXAA\0时间抗锯齿 (TAA)\0")) {
        settings.aaMode = static_cast<AaMode>(aaMode);
        settings.fxaa.enabled = (settings.aaMode == AaMode::Fxaa);
        if (settings.aaMode != AaMode::Taa) {
            settings.taa.viewVelocity = false;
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
        if (ImGui::Checkbox("仅查看运动矢量 (View Velocity)", &taa.viewVelocity) && taa.viewVelocity) {
            taa.viewRejection = false;
        }
        ImGui::Checkbox("启用 TAA 反应遮罩与揭露剔除", &taa.temporalRejection);
        ImGui::SliderFloat("反应遮罩权重 (Reactive Scale)", &taa.reactiveScale, 0.0F, 1.5F, "%.2f");
        ImGui::SliderFloat("遮挡揭露抑制 (Disocclusion Scale)", &taa.disocclusionScale, 0.0F, 1.0F, "%.2f");
        if (ImGui::Checkbox("仅查看 TAA 反应/揭露图 (红=反应 / 绿=揭露)", &taa.viewRejection) && taa.viewRejection) {
            taa.viewVelocity = false;
        }
        ImGui::EndDisabled();
        if (!taaReady) {
            ImGui::TextDisabled("TAA 需要延迟渲染 (Deferred PBR) 与离屏 HDR。");
        }
    } else if (settings.aaMode == AaMode::Fxaa) {
        auto& fxaa = settings.fxaa;
        ImGui::Checkbox("显示 FXAA 边缘", &fxaa.showEdges);
        ImGui::SliderFloat("对比度阈值", &fxaa.contrastThreshold, 0.01F, 0.12F, "%.4f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("相对阈值", &fxaa.relativeThreshold, 0.03F, 0.35F, "%.3f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("亚像素混合", &fxaa.subpixelBlending, 0.0F, 1.0F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
    } else {
        ImGui::Checkbox("仅查看运动矢量 (View Velocity)", &settings.taa.viewVelocity);
    }
    ImGui::PopItemWidth();
}

void DrawSsrControls(RenderSettings& settings) {
    if (!ImGui::CollapsingHeader("屏幕空间反射 (SSR)")) {
        return;
    }
    ImGui::PushItemWidth(std::max(94.0F, ImGui::GetContentRegionAvail().x - 160.0F));
    auto& ssr = settings.ssr;
    const bool hdrReady = settings.UsesHdr();
    ImGui::BeginDisabled(!hdrReady || settings.path != RenderPath::DeferredPbr);
    ImGui::Checkbox("开启不透明物体反射", &ssr.opaqueEnabled);
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!hdrReady || settings.water.mode == WaterMode::Legacy);
    ImGui::Checkbox("开启水面反射", &ssr.waterEnabled);
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!hdrReady);
    int traceMode = static_cast<int>(ssr.traceMode);
    if (ImGui::Combo("SSR 追踪模式", &traceMode, "指数步进 (7A)\0Hi-Z 层次追踪 (13B)\0")) {
        ssr.traceMode = static_cast<SsrTraceMode>(traceMode);
    }
    if (ImGui::Checkbox("仅查看 SSR", &ssr.viewOnly) && ssr.viewOnly) ssr.viewConfidence = false;
    if (ImGui::Checkbox("仅查看 SSR 置信度", &ssr.viewConfidence) && ssr.viewConfidence) ssr.viewOnly = false;
    ImGui::Checkbox("启用 SSR 置信度平滑", &ssr.smoothConfidence);
    ImGui::SliderFloat("SSR 边缘/厚度柔化", &ssr.confidenceSoftness, 0.35F, 1.75F, "%.2f");
    if (ssr.traceMode == SsrTraceMode::HiZ13B) {
        ImGui::SliderInt("最大网格访问数##hizBudget", &ssr.hierarchySteps, 12, 96, "%d", ImGuiSliderFlags_AlwaysClamp);
    } else {
        ImGui::SliderInt("最大步数##exponentialBudget", &ssr.maxSteps, 16, 96, "%d", ImGuiSliderFlags_AlwaysClamp);
    }
    ImGui::SliderFloat("最远距离", &ssr.maxDistance, 4.0F, 36.0F, "%.1f 单位",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("深度厚度", &ssr.thickness, 0.05F, 1.20F, "%.2f 单位",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("最大粗糙度", &ssr.maxRoughness, 0.05F, 0.95F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("SSR 强度", &ssr.intensity, 0.0F, 1.50F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
    ImGui::PopItemWidth();
}

void DrawVolumetricControls(RenderSettings& settings) {
    if (!ImGui::CollapsingHeader("体积光与 3D 体积雾 (Volumetric / Froxel · Step 11B)")) {
        return;
    }
    ImGui::PushItemWidth(std::max(94.0F, ImGui::GetContentRegionAvail().x - 160.0F));
    auto& vol = settings.volumetric;
    const bool available = settings.UsesHdr() && settings.path != RenderPath::Legacy;
    ImGui::BeginDisabled(!available);
    int modeIdx = static_cast<int>(vol.mode);
    if (ImGui::Combo("体积雾模式", &modeIdx, "关闭\0屏幕空间光束 (7B)\0Froxel 3D 体积雾 (11B)\0")) {
        vol.mode = static_cast<VolumetricMode>(modeIdx);
        vol.enabled = vol.mode != VolumetricMode::Off;
    }
    ImGui::Checkbox("仅查看体积雾 (View Fog Only)", &vol.viewOnly);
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
    } else if (vol.mode == VolumetricMode::ScreenSpace7B) {
        ImGui::SliderInt("步进次数", &vol.steps, 16, 64, "%d", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("雾密度", &vol.density, 0.02F, 1.00F, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("各向异性 (g)", &vol.anisotropy, -0.50F, 0.90F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("体积光强度", &vol.intensity, 0.0F, 3.00F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("雾噪声强度", &vol.noiseStrength, 0.0F, 1.00F, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
    }
    ImGui::EndDisabled();
    if (!available) {
        ImGui::TextDisabled("体积雾需要 HDR 和 PBR 渲染。");
    }
    ImGui::PopItemWidth();
}

void DrawBattleVfxControls(CombatVfxSettings& vfx, int particles, int effects,
                           const CinematicCamera& cinematic, CinematicControls& controls) {
    if (!ImGui::CollapsingHeader("战斗特效、折射冰壳与电影镜头 (VFX / WBOIT / F9 · Step 15)")) return;
    ImGui::Checkbox("启用 GPU 战斗 VFX", &vfx.enabled);
    ImGui::Checkbox("启用 WBOIT 顺序无关半透明", &vfx.wboit);
    ImGui::Checkbox("启用折射次表面冰壳", &vfx.refraction);
    ImGui::PushItemWidth(std::max(92.0F, ImGui::GetContentRegionAvail().x - 155.0F));
    ImGui::SliderFloat("VFX 发光强度", &vfx.glow, 0.0F, 3.0F);
    ImGui::SliderFloat("冰壳折射色散强度", &vfx.dispersion, 0.0F, 3.0F);
    ImGui::Text("活跃粒子 %d / 8192，光束与冲击波 %d", particles, effects);
    if (ImGui::Button(cinematic.Active() ? "停止电影巡游 (F9)" : "一键电影巡游 (F9)")) {
        controls.toggleRequested = true;
    }
    ImGui::SliderFloat("巡游速度", &controls.speed, 0.25F, 2.5F, "%.2fx");
    ImGui::Checkbox("暂停时继续巡游", &controls.continuePaused);
    ImGui::Text("巡游进度 %.1f%%", 100.0F * cinematic.Progress());
    ImGui::PopItemWidth();
}

void DrawStep18FungiControls(RenderSettings& settings, PortalRenderer* portals) {
    if (!ImGui::CollapsingHeader("灰蕈旧水坝与传送门 (Step 18/19)")) {
        return;
    }
    auto& f = settings.fungi;
    auto& p = settings.portal;
    ImGui::PushItemWidth(std::max(92.0F, ImGui::GetContentRegionAvail().x - 165.0F));
    ImGui::SliderFloat("果冻菇次表面透射强度", &f.jellySss, 0.0F, 2.5F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("小蘑菇自发光倍率", &f.emissionScale, 0.0F, 3.0F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::TextDisabled("巨型暖橙伞菇：纯不透明零自发光 PBR (RT2 = 0)");
    ImGui::Checkbox("水坝涌泉开关 (双泄洪口)", &settings.water.highGroundSpring);
    ImGui::SeparatorText("实时透视传送门 (Step 19)");
    int pMode = static_cast<int>(p.mode);
    if (ImGui::Combo("传送门渲染模式", &pMode, "能量旋涡 (轻量)\0真·门中门实时透视 (Offscreen + 斜裁剪)\0")) {
        p.mode = static_cast<PortalRenderMode>(pMode);
    }
    ImGui::BeginDisabled(p.mode != PortalRenderMode::TruePerspective);
    ImGui::Checkbox("启用斜近平面裁剪 (Oblique Clip)", &p.obliqueClip);
    int resIdx = p.resolution <= 256 ? 0 : 1;
    if (ImGui::Combo("门内分辨率", &resIdx, "256 x 256\0" "512 x 512\0")) {
        p.resolution = resIdx == 0 ? 256 : 512;
    }
    if (portals != nullptr) {
        ImGui::Combo("门内离屏纹理预览", &p.previewSlot,
                     "门 A 入口 -> 河谷\0门 A 出口 -> 高坝\0门 B 入口 -> 东岸\0门 B 出口 -> 河谷\0");
        const GLuint previewTex = portals->PreviewTexture(p.previewSlot);
        if (previewTex != 0) {
            ImGui::Image(static_cast<ImTextureID>(previewTex), {168.0F, 168.0F}, {0, 1}, {1, 0});
        }
    }
    ImGui::EndDisabled();
    ImGui::PopItemWidth();
}

void DrawLtcControls(LtcSettings& ltc, bool& calibration, int activeLights) {
    if (!ImGui::CollapsingHeader("多边形面光源 (LTC · Step 14C)")) return;
    ImGui::Checkbox("启用 LTC 多边形面光源", &ltc.enabled);
    ImGui::BeginDisabled(!ltc.enabled);
    ImGui::Checkbox("启用水面 LTC 反射", &ltc.water);
    ImGui::Checkbox("双面发光 (Two-Sided)", &ltc.twoSided);
    ImGui::Checkbox("仅查看 LTC 光照", &ltc.viewOnly);
    ImGui::Checkbox("显示 LTC 演示大光板", &ltc.demo);
    ImGui::PushItemWidth(std::max(95.0F, ImGui::GetContentRegionAvail().x - 146.0F));
    ImGui::SliderFloat("面光源强度", &ltc.intensity, 0.0F, 3.0F);
    if (ltc.demo) {
        ImGui::SliderFloat("演示光板尺寸", &ltc.panelSize, 0.25F, 1.8F);
        ImGui::SliderFloat("演示光板亮度", &ltc.panelPower, 1.0F, 24.0F);
        ImGui::Checkbox("显示 PBR 校准球阵##ltc", &calibration);
    }
    ImGui::PopItemWidth();
    ImGui::EndDisabled();
    ImGui::Text("当前活跃面光源 %d / %d", activeLights, LtcAreaLights::kMaxLights);
    ImGui::TextDisabled("LTC 耗时计入延迟光照或前向绘制及水面");
}

void DrawCloudControls(CloudSettings& clouds, GLuint shadow) {
    if (!ImGui::CollapsingHeader("3D 体积云与动态云影 (Volumetric Clouds · Step 14B)")) return;
    ImGui::Checkbox("启用 3D 体积云", &clouds.enabled);
    ImGui::Checkbox("启用地面与 Froxel 动态云影", &clouds.shadows);
    ImGui::PushItemWidth(std::max(95.0F, ImGui::GetContentRegionAvail().x - 166.0F));
    ImGui::SliderFloat("云层覆盖率 (Coverage)", &clouds.coverage, 0.0F, 1.0F);
    ImGui::SliderFloat("云层密度", &clouds.density, 0.0F, 2.0F);
    ImGui::SliderFloat("风速漂移倍率", &clouds.wind, 0.0F, 4.0F);
    ImGui::SliderFloat("银边散射强度", &clouds.silver, 0.0F, 3.0F);
    ImGui::SliderFloat("云影压暗强度", &clouds.darken, 0.0F, 0.8F);
    ImGui::PopItemWidth();
    ImGui::BeginDisabled(!clouds.shadows);
    ImGui::Checkbox("仅查看云影图", &clouds.viewShadow);
    ImGui::EndDisabled();
    if (clouds.shadows) ImGui::Image(static_cast<ImTextureID>(shadow), {148.0F, 74.0F});
}

void DrawSsgiAndPomControls(RenderSettings& settings, const Vxgi& voxels, const GpuTimer& timer) {
    if (!ImGui::CollapsingHeader("全局光照 (SSGI / VXGI)")) {
        return;
    }
    ImGui::PushItemWidth(std::max(94.0F, ImGui::GetContentRegionAvail().x - 155.0F));
    const bool deferred = settings.path == RenderPath::DeferredPbr;
    int mode = static_cast<int>(settings.giMode);
    ImGui::BeginDisabled(!deferred);
    if (ImGui::Combo("全局光照模式", &mode,
                     "关闭\0屏幕空间 SSGI (9A)\0世界空间 VXGI (14A)\0")) {
        settings.giMode = static_cast<GiMode>(mode);
    }
    ImGui::EndDisabled();
    if (ImGui::BeginTabBar("indirectAndRelief")) {
        if (ImGui::BeginTabItem("世界空间 (VXGI)")) {
            auto& vxgi = settings.vxgi;
            const bool active = deferred && settings.giMode == GiMode::Vxgi;
            ImGui::BeginDisabled(!active);
            int filter = static_cast<int>(vxgi.filter);
            if (ImGui::Combo("VXGI 过滤模式", &filter, "各向同性 Mip (14A)\0各向异性 6 方向 Mip (16B)\0")) {
                vxgi.filter = static_cast<VxgiFilter>(filter);
            }
            ImGui::Text("体素纹理显存约 %.2f MiB", voxels.TextureMiB());
            if (const auto& sample = timer.Latest()) {
                ImGui::Text("注入与滤波 %.3f ms   锥追踪 %.3f ms", sample->vxgiInject, sample->vxgiTrace);
            }
            ImGui::Checkbox("仅查看 VXGI 间接光", &vxgi.viewOnly);
            ImGui::SliderFloat("VXGI 漫反射强度", &vxgi.diffuse, 0.0F, 2.0F, "%.2f");
            ImGui::SliderFloat("VXGI 镜面锥强度", &vxgi.specular, 0.0F, 1.0F, "%.2f");
            ImGui::SliderFloat("追踪最大距离##vxgi", &vxgi.distance, 0.5F, 8.0F, "%.2f 单位");
            ImGui::SliderFloat("法线起点偏移", &vxgi.normalOffset, 0.5F, 3.0F, "%.2f 体素");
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
            ImGui::EndDisabled();
            if (active && voxels.Ready() && (firstMip == 0 || voxels.HasDirectionalMips())) {
                voxels.Preview(vxgi);
                ImGui::TextUnformatted("3D 体素切片预览");
                ImGui::Image(static_cast<ImTextureID>(voxels.SliceTexture()), ImVec2(240.0F, 120.0F));
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("全局光照 (SSGI)")) {
            auto& ssgi = settings.ssgi;
            const bool available = settings.path == RenderPath::DeferredPbr;
            ImGui::BeginDisabled(!available);
            ImGui::Checkbox("仅查看 SSGI (调试视图)", &ssgi.viewOnly);
            ImGui::SliderInt("每像素射线数", &ssgi.rays, 1, 12, "%d", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("追踪距离", &ssgi.distance, 0.5F, 6.0F, "%.2f 单位", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("间接光强度", &ssgi.intensity, 0.0F, 1.75F, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("厚度容差", &ssgi.thickness, 0.04F, 0.32F, "%.2f 单位", ImGuiSliderFlags_AlwaysClamp);
            ImGui::EndDisabled();
            if (!available) {
                ImGui::TextDisabled("SSGI 需要延迟 PBR 渲染。");
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("视差遮蔽 (POM)")) {
            auto& pom = settings.pom;
            const bool available = settings.path != RenderPath::Legacy;
            ImGui::BeginDisabled(!available);
            ImGui::Checkbox("启用视差遮蔽 (POM)", &pom.enabled);
            ImGui::BeginDisabled(!pom.enabled);
            ImGui::Checkbox("启用凹槽自阴影", &pom.selfShadow);
            ImGui::SliderFloat("凹凸深度", &pom.depth, 0.0F, 0.16F, "%.3f 单位", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderInt("最大步数", &pom.maxLayers, pom.minLayers, 28, "%d", ImGuiSliderFlags_AlwaysClamp);
            ImGui::EndDisabled();
            ImGui::EndDisabled();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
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

RenderDebugPanel::RenderDebugPanel(GLFWwindow* window) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    LoadDebugFont(io);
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

void RenderDebugPanel::BeginFrame() const {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
}

bool RenderDebugPanel::CapturesMouse() const {
    return m_visible && ImGui::GetIO().WantCaptureMouse;
}

bool RenderDebugPanel::CapturesKeyboard() const {
    return m_visible && ImGui::GetIO().WantCaptureKeyboard;
}

void DrawSpotShadowAndDofControls(RenderSettings& settings, const SpotShadowAtlas& spotShadows) {
    if (!ImGui::CollapsingHeader("聚光灯阴影与移轴景深 (DoF)")) {
        return;
    }
    ImGui::PushItemWidth(std::max(94.0F, ImGui::GetContentRegionAvail().x - 165.0F));
    if (ImGui::BeginTabBar("Step8BControls")) {
        if (ImGui::BeginTabItem("聚光灯阴影")) {
            auto& spot = settings.spotShadows;
            const bool available = settings.path != RenderPath::Legacy;
            ImGui::BeginDisabled(!available);
            ImGui::Checkbox("开启聚光灯阴影", &spot.enabled);
            ImGui::Checkbox("开启体积光阴影", &spot.volumetricShadows);
            ImGui::SliderFloat("聚光灯阴影偏移", &spot.bias, 0.0002F, 0.0100F, "%.4f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::Text("图集占用 %d / %d（2048 x 2048）",
                        spotShadows.ActiveSlotCount(), SpotShadowAtlas::kMaxSlots);
            if (spot.enabled && spotShadows.ActiveSlotCount() > 0) {
                const float side = std::min(220.0F, ImGui::GetContentRegionAvail().x);
                ImGui::TextUnformatted("4 x 4 聚光灯阴影图集");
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
            if (!available) {
                ImGui::TextDisabled("聚光灯阴影需要 PBR 渲染。");
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("移轴景深 (DoF)")) {
            auto& dof = settings.dof;
            const bool available = settings.UsesHdr() && settings.path != RenderPath::Legacy;
            ImGui::BeginDisabled(!available);
            ImGui::Checkbox("开启景深", &dof.enabled);
            ImGui::Checkbox("查看弥散圆 (CoC)", &dof.viewCoC);
            if (dof.viewCoC) {
                ImGui::TextUnformatted("绿：合焦  红：近景  蓝：远景");
            }
            int mode = static_cast<int>(dof.mode);
            if (ImGui::Combo("对焦模式", &mode, "点塔自动对焦\0全景移轴\0手动对焦\0")) {
                dof.mode = static_cast<DofMode>(mode);
            }
            ImGui::SliderFloat("光圈", &dof.aperture, 0.10F, 2.50F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("最大模糊半径", &dof.maxBlurPx, 2.0F, 20.0F, "%.1f 像素",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("合焦范围", &dof.focusRange, 0.5F, 8.0F, "%.1f 单位",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::BeginDisabled(dof.mode != DofMode::Manual);
            ImGui::SliderFloat("手动对焦距离", &dof.manualFocusDistance, 3.0F, 40.0F, "%.1f 单位",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::EndDisabled();
            ImGui::SliderInt("Vogel 采样数", &dof.sampleCount, 8, 32, "%d",
                             ImGuiSliderFlags_AlwaysClamp);
            ImGui::EndDisabled();
            if (!available) {
                ImGui::TextDisabled("景深需要 HDR 和 PBR 渲染。");
            }
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::PopItemWidth();
}

void DrawStep10AControls(RenderSettings& settings, const RenderPipeline& pipeline) {
    if (!ImGui::CollapsingHeader("电影后处理与软粒子 (Motion Blur / Auto-Exposure / 3D LUT · Step 10A)")) {
        return;
    }
    ImGui::PushItemWidth(ImGui::GetFontSize() * 10.5F);
    const bool deferredHdr = settings.path == RenderPath::DeferredPbr && settings.UsesHdr();

    ImGui::SeparatorText("动态模糊 (McGuire 2012)");
    ImGui::BeginDisabled(!deferredHdr);
    ImGui::Checkbox("启用动态模糊 (Motion Blur)", &settings.motionBlur.enabled);
    ImGui::Checkbox("仅查看 Tile 速度场", &settings.motionBlur.viewTileVelocity);
    ImGui::BeginDisabled(!settings.motionBlur.enabled && !settings.motionBlur.viewTileVelocity);
    ImGui::SliderFloat("快门强度", &settings.motionBlur.shutterStrength, 0.0F, 2.0F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderInt("采样数", &settings.motionBlur.sampleCount, 3, 15, "%d",
                     ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("最大模糊半径", &settings.motionBlur.maxBlurPx, 4.0F, 24.0F, "%.0f 像素",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    if (!deferredHdr) {
        ImGui::TextDisabled("动态模糊需要延迟 PBR + HDR 速度缓冲。");
    }

    ImGui::SeparatorText("自动曝光 (256-Bin Compute Histogram)");
    ImGui::BeginDisabled(!settings.UsesHdr());
    ImGui::Checkbox("启用自动曝光 (Auto Exposure)", &settings.autoExposure.enabled);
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
    ImGui::Text("当前自适应曝光: %.3f (目标 %.3f · 均亮 %.3f)",
                pipeline.AdaptedExposure(), pipeline.TargetExposure(), pipeline.AdaptedLuminance());
    ImGui::EndDisabled();

    ImGui::SeparatorText("电影调色 (3D LUT) 与暗角");
    ImGui::Checkbox("启用 3D LUT 调色", &settings.colorGrading.lutEnabled);
    ImGui::BeginDisabled(!settings.colorGrading.lutEnabled);
    ImGui::SliderFloat("调色强度", &settings.colorGrading.lutStrength, 0.0F, 1.0F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
    ImGui::SliderFloat("暗角强度", &settings.colorGrading.vignetteIntensity, 0.0F, 0.60F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();

    ImGui::SeparatorText("GPU 软粒子 (Soft Particles)");
    const bool gpuParticles = settings.particles.mode == ParticleMode::GpuCompute;
    ImGui::BeginDisabled(!gpuParticles);
    ImGui::Checkbox("启用软粒子 (Soft Particles)", &settings.particles.softParticles);
    ImGui::BeginDisabled(!settings.particles.softParticles);
    ImGui::SliderFloat("柔化深度距离", &settings.particles.softParticleFade, 0.05F, 1.00F, "%.2f 单位",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    if (!gpuParticles) {
        ImGui::TextDisabled("软粒子仅在 GPU Compute 粒子模式下生效。");
    }

    ImGui::PopItemWidth();
}

void DrawStep10BControls(RenderSettings& settings, int activeDecals) {
    if (!ImGui::CollapsingHeader("接触阴影与延迟贴花 (Contact Shadows & Decals · Step 10B)")) {
        return;
    }
    ImGui::PushItemWidth(ImGui::GetFontSize() * 10.5F);
    const bool deferredHdr = settings.path == RenderPath::DeferredPbr && settings.UsesHdr();

    ImGui::SeparatorText("屏幕空间接触阴影 (Contact Shadows)");
    ImGui::BeginDisabled(!deferredHdr);
    ImGui::Checkbox("启用接触阴影 (Contact Shadows)", &settings.contactShadows.enabled);
    ImGui::Checkbox("仅查看接触阴影", &settings.contactShadows.viewOnly);
    ImGui::BeginDisabled(!settings.contactShadows.enabled && !settings.contactShadows.viewOnly);
    ImGui::SliderInt("步进次数", &settings.contactShadows.steps, 6, 16, "%d",
                     ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("追踪距离", &settings.contactShadows.maxDistance, 0.10F, 1.00F, "%.2f 单位",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("厚度容差", &settings.contactShadows.thickness, 0.02F, 0.25F, "%.3f 单位",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("阴影强度", &settings.contactShadows.intensity, 0.0F, 1.0F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();

    ImGui::SeparatorText("G-Buffer 延迟贴花 (Deferred Decals)");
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
        ImGui::TextDisabled("接触阴影与延迟贴花需要延迟 PBR + HDR 路径。");
    }
    ImGui::PopItemWidth();
}

void DrawStep11AControls(RenderSettings& settings, const PbrRenderer& pbr) {
    if (!ImGui::CollapsingHeader("物理大气散射天空 (Hillaire 2020 · Step 11A)")) {
        return;
    }
    ImGui::PushItemWidth(ImGui::GetFontSize() * 10.5F);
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
    ImGui::Image(static_cast<ImTextureID>(atmo.TransmittanceTexture()), {std::min(avail, 256.0F), 52.0F}, {0, 1}, {1, 0});
    ImGui::BeginGroup();
    ImGui::TextDisabled("Multi-Scat (32x32)");
    ImGui::Image(static_cast<ImTextureID>(atmo.MultiScatTexture()), {76.0F, 76.0F}, {0, 1}, {1, 0});
    ImGui::EndGroup();
    ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::TextDisabled("Sky-View LUT (192x108)");
    ImGui::Image(static_cast<ImTextureID>(atmo.SkyViewTexture()), {std::min(avail - 88.0F, 168.0F), 76.0F}, {0, 1}, {1, 0});
    ImGui::EndGroup();

    ImGui::EndDisabled();
    ImGui::EndDisabled();
    if (!pbrEnabled) {
        ImGui::TextDisabled("物理大气散射需要开启 PBR 渲染路径。");
    }
    ImGui::PopItemWidth();
}

void DrawStep12AControls(RenderSettings& settings, const GpuDrivenStats& stats, const HiZPyramid* hiz) {
    if (!ImGui::CollapsingHeader("GPU 驱动渲染与 Hi-Z 遮挡剔除 (Step 12A / 13B)")) {
        return;
    }
    ImGui::PushItemWidth(ImGui::GetFontSize() * 10.5F);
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
        ImGui::SliderInt("Mip 层级", &settings.gpuDriven.hizPreviewMip, 0, maxPreviewMip, "Mip %d",
                         ImGuiSliderFlags_AlwaysClamp);
        const float avail = std::max(140.0F, ImGui::GetContentRegionAvail().x);
        const float w = std::min(avail, 256.0F);
        ImGui::Image(static_cast<ImTextureID>(hiz->PreviewTexture()), {w, w * 9.0F / 16.0F}, {0, 1}, {1, 0});
    }

    ImGui::EndDisabled();
    if (!deferredStatic) {
        ImGui::TextDisabled("GPU 驱动 MDI 需要延迟 PBR 且启用静态 glTF 模型。");
    }
    ImGui::PopItemWidth();
}

void DrawStep13AControls(RenderSettings& settings) {
    if (!ImGui::CollapsingHeader("地形材质与潮汐干湿 (Height-Lerp & Wetness · Step 13A)")) {
        return;
    }
    ImGui::PushItemWidth(std::max(94.0F, ImGui::GetContentRegionAvail().x - 170.0F));
    const bool pbrReady = settings.path != RenderPath::Legacy;
    auto& t = settings.terrain;
    ImGui::BeginDisabled(!pbrReady);
    ImGui::Checkbox("启用地形 PBR 阵列 (Height-Lerp)", &t.enabled);
    ImGui::BeginDisabled(!t.enabled);
    ImGui::SliderFloat("高度混合锐度 (Blend Depth)", &t.heightBlendDepth, 0.03F, 0.60F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("功能格色标保留强度", &t.markerPreserve, 0.00F, 1.00F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
    ImGui::Separator();
    ImGui::Checkbox("启用潮汐动态干湿 (Dynamic Wetness)", &t.dynamicWetness);
    ImGui::BeginDisabled(!t.dynamicWetness && !t.viewWetness);
    ImGui::SliderFloat("晒干速率 (Dry Rate)", &t.dryRate, 0.02F, 0.40F, "%.2f /秒",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("湿润压暗强度", &t.wetDarken, 0.00F, 0.75F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("湿润最低粗糙度", &t.wetMinRoughness, 0.05F, 0.35F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
    ImGui::Checkbox("仅查看湿润度图 (View Wetness)", &t.viewWetness);
    ImGui::EndDisabled();
    if (!pbrReady) {
        ImGui::TextDisabled("地形 PBR 阵列与潮汐干湿需要 Forward 或 Deferred PBR 路径。");
    }
    ImGui::PopItemWidth();
}

void RenderDebugPanel::Draw(RenderSettings& settings, const RenderPipeline& pipeline, const GpuTimer& timer,
                            const ShadowMap& shadowMap, const SpotShadowAtlas& spotShadows,
                            const PbrRenderer& pbr, int activeLights, int activeParticles, int activeDecals,
                            const GpuDrivenStats& gpuStats, const HiZPyramid* hiz, const Vxgi& voxels, GLuint cloudShadow,
                            int activeLtcLights, int vfxParticles, int vfxEffects, const CinematicCamera& cinematic,
                            CinematicControls& cinematicControls, LevelId currentLevel,
                            std::optional<LevelId>& requestedLevel, PortalRenderer* portals) {
    if (m_visible) {
        const auto display = ImGui::GetIO().DisplaySize;
        const float maxHeight = std::clamp(display.y - 72.0F, 160.0F, 700.0F);
        const float maxWidth = std::clamp(display.x - 24.0F, 360.0F, 900.0F);
        ImGui::SetNextWindowPos({12, 60}, ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize({std::min(450.0F, maxWidth), std::min(510.0F, maxHeight)}, ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSizeConstraints({360, 160}, {maxWidth, maxHeight});
        m_expanded = ImGui::Begin("渲染调试台 (F1)###RenderingDebug");
        if (m_expanded) {
            int levelIdx = static_cast<int>(currentLevel);
            if (ImGui::Combo("当前关卡 (F2)", &levelIdx, "经典试验场 (Classic)\0灰蕈旧水坝 (Fungi Old Dam)\0")) {
                const auto picked = static_cast<LevelId>(levelIdx);
                if (picked != currentLevel) {
                    requestedLevel = picked;
                }
            }
            DrawPresetBar(settings);
            ImGui::Separator();
            const bool renderedOffscreen = settings.UsesHdr();
            bool hdr = renderedOffscreen;
            ImGui::BeginDisabled(settings.path == RenderPath::DeferredPbr);
            if (ImGui::Checkbox("使用离屏 HDR", &hdr)) {
                settings.offscreen = hdr;
            }
            ImGui::EndDisabled();
            ImGui::BeginDisabled(!settings.UsesHdr());
            int toneMapping = settings.aces ? 1 : 0;
            if (ImGui::Combo("色调映射", &toneMapping, "关闭\0电影色调 (ACES Filmic)\0")) {
                settings.aces = toneMapping == 1;
            }
            ImGui::SliderFloat("曝光", &settings.exposure, 0.10F, 4.0F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::EndDisabled();
            ImGui::Checkbox("不透明物体线框", &settings.wireframe);
            ImGui::Checkbox("使用静态 glTF 模型", &settings.useStaticModels);
            DrawShadowControls(settings.shadows, shadowMap, m_previewMode);
            DrawPbrControls(settings.pbr, pbr.Ibl());
            DrawDeferredControls(settings, activeLights, pipeline.TileGrid());
            DrawPostControls(settings, pipeline);
            DrawWaterAndParticlesControls(settings, activeParticles);
            DrawAntiAliasingControls(settings, pipeline);
            DrawSsrControls(settings);
            DrawVolumetricControls(settings);
            DrawSpotShadowAndDofControls(settings, spotShadows);
            DrawSsgiAndPomControls(settings, voxels, timer);
            DrawCloudControls(settings.clouds, cloudShadow);
            DrawLtcControls(settings.ltc, settings.pbr.calibration, activeLtcLights);
            DrawBattleVfxControls(settings.combatVfx, vfxParticles, vfxEffects, cinematic, cinematicControls);
            DrawStep18FungiControls(settings, portals);
            DrawStep10AControls(settings, pipeline);
            DrawStep10BControls(settings, activeDecals);
            DrawStep11AControls(settings, pbr);
            DrawStep12AControls(settings, gpuStats, hiz);
            DrawStep13AControls(settings);

            ImGui::SeparatorText("缓冲预览");
            const glm::ivec2 extent = pipeline.Size();
            if (renderedOffscreen && pipeline.ColorTexture() && pipeline.DepthPreviewTexture()) {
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

            ImGui::SeparatorText("GPU 耗时");
            ImGui::Text("帧率 %.1f FPS", ImGui::GetIO().Framerate);
            if (const auto& sample = timer.Latest()) {
                ImGui::Text("%s · %d 盏灯", DisplayPathLabel(sample->path, sample->deferredMode), sample->lightCount);
                if (sample->shadowLayers > 0) {
                    ImGui::TextDisabled("方向光阴影层数 %d", sample->shadowLayers);
                } else {
                    ImGui::TextDisabled("方向光阴影已关闭");
                }
                if (ImGui::SmallButton("复制性能数据 (CSV)##copyGpuCsv")) {
                    const auto* rendererStr = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
                    char csv[1400];
                    std::snprintf(csv, sizeof(csv),
                                  "GPU,Path,Lights,Shadow,SpotShadow,Opaque or Geometry,HiZBuildPass,Tile Cull,SSAO,Deferred Light,Skybox,SSR,Fluid Sim,Water,Transparent,Particle Compute,Particle Draw,Volumetric,Bokeh DoF,Bloom,Present,FXAA,Overlay/HUD,Total GPU,SSGI,TAA,MotionBlur,AutoExposure,DecalPass,AtmospherePass,GpuCullPass,VxgiInjectPass,VxgiTracePass,CloudPass,CloudShadowPass,LtcAreaLights,VfxComputePass,WboitPass,PortalPass\n"
                                  "\"%s\",%s,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%d,%.3f,%.3f,%.3f",
                                  rendererStr ? rendererStr : "Unknown",
                                  CsvPathLabel(sample->path, sample->deferredMode), sample->lightCount, sample->shadow,
                                  sample->spotShadow, sample->opaque, sample->hizBuild,
                                  sample->path == RenderPath::DeferredPbr ? sample->tileCull : 0.0,
                                  sample->ssao, sample->path == RenderPath::DeferredPbr ? sample->deferredLight : 0.0,
                                  sample->skybox, sample->ssr, sample->fluidSim, sample->water, sample->transparent,
                                  sample->particleCompute, sample->particleDraw, sample->volumetric, sample->dof,
                                  sample->bloom, sample->offscreen ? sample->present : 0.0,
                                  sample->fxaa, sample->overlay, sample->total, sample->ssgi, sample->taa,
                                  sample->motionBlur, sample->autoExposure, sample->decal, sample->atmosphere,
                                  sample->gpuCull, sample->vxgiInject, sample->vxgiTrace, sample->clouds, sample->cloudShadow,
                                  sample->ltcLights, sample->vfxCompute, sample->wboit, sample->portal);
                    ImGui::SetClipboardText(csv);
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
                    row("体积光", sample->volumetric);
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
        ImGui::End();
        if (m_expanded && settings.pbr.calibration && pbr.CalibrationTexture() != 0) {
            DrawCalibrationWindow(pbr.CalibrationTexture());
        }
    }
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}
