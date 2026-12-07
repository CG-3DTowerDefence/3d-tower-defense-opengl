#include "RenderDebugPanel.h"
#include "PbrRenderer.h"

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <cstdio>
#include <stdexcept>

namespace {

void DrawShadowPreview(const ShadowMap& shadowMap, bool renderedShadows, int& previewMode) {
    if (!renderedShadows) {
        ImGui::TextDisabled("Shadow depth not rendered");
        return;
    }
    ImGui::Text("Shadow depth map (%d x %d per layer)", ShadowMap::kResolution, ShadowMap::kResolution);
    if (shadowMap.PassCount() == 1) {
        const float side = std::min(185.0F, ImGui::GetContentRegionAvail().x);
        ImGui::Image(static_cast<ImTextureID>(shadowMap.DepthTexture()), {side, side}, {0, 1}, {1, 0});
        return;
    }

    ImGui::Combo("Layers", &previewMode, "All (2x2)\0Layer 0\0Layer 1\0Layer 2\0Layer 3\0");
    const float width = ImGui::GetContentRegionAvail().x;
    const auto drawLayer = [&](int layer, float side) {
        ImGui::BeginGroup();
        ImGui::Text("Layer %d   %.1f units", layer, shadowMap.CascadeSplits()[layer]);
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
    if (!ImGui::CollapsingHeader("Shadows (Step 2B)")) {
        return;
    }
    ImGui::PushItemWidth(std::max(95.0F, ImGui::GetContentRegionAvail().x - 144.0F));
    const bool renderedShadows = settings.enabled;
    ImGui::Checkbox("Enable Shadows", &settings.enabled);
    int mode = settings.cascaded ? 1 : 0;
    if (ImGui::Combo("Shadow Mode", &mode, "Single (2A)\0CSM (4 Cascades)\0")) {
        settings.cascaded = mode == 1;
    }

    if (ImGui::BeginTabBar("Shadow debug tabs")) {
        if (ImGui::BeginTabItem("Light & Filter")) {
            ImGui::SliderFloat("Light Azimuth", &settings.azimuth, -180.0F, 180.0F, "%.1f deg",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Light Elevation", &settings.elevation, 10.0F, 85.0F, "%.1f deg",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Bias", &settings.bias, 0.0F, 0.003F, "%.5f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Slope Bias", &settings.slopeBias, 0.0F, 0.006F, "%.5f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::Combo("Filter Mode", &settings.pcfMode, "Hard\0PCF 3x3\0PCF 5x5\0PCSS\0");
            if (settings.pcfMode == 3) {
                ImGui::SliderFloat("Light Size", &settings.lightSize, 0.005F, 0.30F, "%.3f",
                                   ImGuiSliderFlags_AlwaysClamp);
                ImGui::SliderFloat("Max Filter Radius", &settings.maxFilterRadius, 0.04F, 1.20F, "%.2f units",
                                   ImGuiSliderFlags_AlwaysClamp);
            } else if (settings.pcfMode != 0) {
                if (settings.cascaded) {
                    ImGui::SliderFloat("PCF Radius", &settings.worldPcfRadius, 0.002F, 0.10F, "%.3f units",
                                       ImGuiSliderFlags_AlwaysClamp);
                } else {
                    ImGui::SliderFloat("PCF Radius", &settings.pcfRadius, 0.25F, 4.0F, "%.2f texels",
                                       ImGuiSliderFlags_AlwaysClamp);
                }
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Cascades")) {
            ImGui::BeginDisabled(!settings.cascaded);
            auto& cascades = settings.cascades;
            ImGui::SliderFloat("Cascade Lambda", &cascades.lambda, 0.0F, 1.0F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Shadow Max Distance", &cascades.maxDistance, 12.0F, 64.0F, "%.1f units",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::Checkbox("Stabilize (Sphere + Texel Snap)", &cascades.stabilize);
            ImGui::Checkbox("Cascade Blend", &cascades.blend);
            ImGui::Checkbox("Visualize Cascades", &cascades.visualize);
            ImGui::EndDisabled();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Depth Preview")) {
            DrawShadowPreview(shadowMap, renderedShadows, previewMode);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::PopItemWidth();
}

void DrawPbrControls(PbrSettings& settings, const IblEnvironment& ibl) {
    if (!ImGui::CollapsingHeader("PBR & IBL (Step 3)")) {
        return;
    }
    ImGui::PushItemWidth(std::max(95.0F, ImGui::GetContentRegionAvail().x - 158.0F));
    ImGui::Checkbox("Enable IBL Diffuse", &settings.diffuse);
    ImGui::Checkbox("Enable IBL Specular", &settings.specular);
    ImGui::Checkbox("Show Skybox", &settings.skybox);
    ImGui::Checkbox("Show PBR Calibration Spheres", &settings.calibration);
    ImGui::SliderFloat("Sun Intensity", &settings.sunIntensity, 0.0F, 8.0F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("IBL Intensity", &settings.iblIntensity, 0.0F, 3.0F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("Normal Map Strength", &settings.normalStrength, 0.0F, 2.0F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::Combo("Debug View", &settings.debugView,
                 "Final Lit\0Albedo\0World Normal\0Metallic\0Roughness\0AO\0Emissive\0");
    ImGui::Text("Environment source: %s", ibl.ExternalHdr() ? "HDR file" : "Procedural HDR sky");
    if (const auto elapsed = ibl.PrecomputeMilliseconds()) {
        ImGui::Text("Startup IBL GPU time: %.1f ms", *elapsed);
    } else {
        ImGui::TextDisabled("Waiting for IBL GPU timestamp...");
    }
    ImGui::TextUnformatted("BRDF integration LUT (R/G)");
    ImGui::Image(static_cast<ImTextureID>(ibl.BrdfTexture()), {136, 136}, {0, 1}, {1, 0});
    ImGui::PopItemWidth();
}

const char* PathLabel(RenderPath path, DeferredMode mode) {
    switch (path) {
        case RenderPath::ForwardPbr: return "Forward PBR";
        case RenderPath::DeferredPbr:
            return mode == DeferredMode::Tiled ? "Deferred Tiled (4B)" : "Deferred Fullscreen (4A)";
        default: return "Legacy";
    }
}

void DrawDeferredControls(RenderSettings& settings, int activeLights, glm::ivec2 tiles) {
    if (!ImGui::CollapsingHeader("Deferred & Lights (Step 4)")) {
        return;
    }
    ImGui::PushItemWidth(std::max(94.0F, ImGui::GetContentRegionAvail().x - 173.0F));
    int path = static_cast<int>(settings.path);
    if (ImGui::Combo("Render Path", &path, "Legacy\0Forward PBR\0Deferred PBR\0")) {
        settings.path = static_cast<RenderPath>(path);
    }
    ImGui::BeginDisabled(settings.path != RenderPath::DeferredPbr);
    int mode = static_cast<int>(settings.deferredMode);
    if (ImGui::Combo("Deferred Mode", &mode, "Fullscreen (4A)\0Tiled Compute (4B)\0")) {
        settings.deferredMode = static_cast<DeferredMode>(mode);
    }
    ImGui::EndDisabled();
    auto& lights = settings.lights;
    ImGui::BeginDisabled(settings.path == RenderPath::Legacy);
    ImGui::Checkbox("Enable Dynamic Lights", &lights.enabled);
    ImGui::BeginDisabled(!lights.enabled);
    ImGui::Checkbox("Tower Spotlights", &lights.towers);
    ImGui::SliderFloat("Tower Intensity", &lights.towerIntensity, 0.0F, 16.0F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::Checkbox("Projectile Lights", &lights.projectiles);
    ImGui::SliderFloat("Projectile Intensity", &lights.projectileIntensity, 0.0F, 10.0F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::Checkbox("Resonance Lights", &lights.resonance);
    ImGui::SliderFloat("Resonance Intensity", &lights.resonanceIntensity, 0.0F, 6.0F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderInt("Extra Stress Lights", &lights.extra, 0, LightSettings::kMaxStressLights,
                     "%d", ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
    ImGui::Text("Active lights: %d", activeLights);
    ImGui::EndDisabled();
    ImGui::BeginDisabled(settings.path != RenderPath::DeferredPbr);
    ImGui::Combo("G-Buffer View", &settings.gbufferView,
                 "Final Lit\0Albedo\0World Normal\0Metallic\0Roughness\0AO\0Emissive\0GBuffer Depth\0");
    ImGui::Checkbox("Show Tile Light Heatmap", &settings.tileHeatmap);
    ImGui::BeginDisabled(!settings.tileHeatmap);
    ImGui::SliderFloat("Heatmap Opacity", &settings.heatmapOpacity, 0.0F, 1.0F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
    ImGui::Text("%d x %d tiles (%d x %d pixels)", tiles.x, tiles.y,
                TileLights::kTileSize, TileLights::kTileSize);
    ImGui::EndDisabled();
    ImGui::PopItemWidth();
}

void DrawPostControls(RenderSettings& settings, const RenderPipeline& pipeline) {
    if (!ImGui::CollapsingHeader("Post-Processing & SSAO (Step 5A)")) {
        return;
    }
    ImGui::PushItemWidth(std::max(94.0F, ImGui::GetContentRegionAvail().x - 152.0F));
    if (ImGui::BeginTabBar("Post effect controls")) {
        if (ImGui::BeginTabItem("Bloom")) {
            auto& bloom = settings.bloom;
            const bool available = settings.path != RenderPath::Legacy && settings.UsesHdr();
            ImGui::BeginDisabled(!available);
            ImGui::Checkbox("Enable Bloom", &bloom.enabled);
            ImGui::BeginDisabled(!bloom.enabled);
            ImGui::Checkbox("View Bloom Only", &bloom.only);
            ImGui::SliderFloat("Threshold", &bloom.threshold, 0.0F, 6.0F, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Soft Knee", &bloom.knee, 0.0F, 2.0F, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Intensity", &bloom.intensity, 0.0F, 0.6F, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Filter Radius", &bloom.radius, 0.25F, 3.0F, "%.2f texels",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::EndDisabled();
            ImGui::EndDisabled();
            if (!available) {
                ImGui::TextDisabled("Bloom requires an HDR PBR path.");
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("SSAO")) {
            auto& ao = settings.ssao;
            const bool available = settings.path == RenderPath::DeferredPbr;
            ImGui::BeginDisabled(!available);
            ImGui::Checkbox("Enable SSAO", &ao.enabled);
            int view = static_cast<int>(ao.view);
            if (ImGui::Combo("View SSAO Only", &view, "Final Lit\0Raw\0Bilateral\0")) {
                ao.view = static_cast<SsaoView>(view);
            }
            ImGui::SliderFloat("Radius", &ao.radius, 0.15F, 2.0F, "%.2f units",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Bias", &ao.bias, 0.0F, 0.18F, "%.3f units", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Power", &ao.power, 0.5F, 4.0F, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::EndDisabled();
            if (!available) {
                ImGui::TextDisabled("SSAO uses the deferred G-Buffer.");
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
                    ImGui::TextUnformatted(raw ? "Raw AO" : "Bilateral AO");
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

void DrawCalibrationWindow(GLuint texture) {
    ImGui::SetNextWindowPos({410, 66}, ImGuiCond_FirstUseEver);
    const float initialSide = std::min(520.0F, ImGui::GetIO().DisplaySize.y * 0.70F);
    ImGui::SetNextWindowSize({initialSide, initialSide}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin("PBR Calibration Spheres")) {
        ImGui::TextUnformatted("Roughness 0.05 (left) to 1.0 (right)");
        ImGui::TextUnformatted("Metallic 0.0 (bottom) to 1.0 (top)");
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

void RenderDebugPanel::Draw(RenderSettings& settings, const RenderPipeline& pipeline, const GpuTimer& timer,
                            const ShadowMap& shadowMap, const PbrRenderer& pbr, int activeLights) {
    if (m_visible) {
        const float maxHeight = std::clamp(ImGui::GetIO().DisplaySize.y - 72.0F, 160.0F, 700.0F);
        ImGui::SetNextWindowPos({12, 60}, ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize({376, std::min(432.0F, maxHeight)}, ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSizeConstraints({270, 160}, {900, maxHeight});
        m_expanded = ImGui::Begin("Rendering Debug (F1)");
        if (m_expanded) {
            const bool renderedOffscreen = settings.UsesHdr();
            bool hdr = renderedOffscreen;
            ImGui::BeginDisabled(settings.path == RenderPath::DeferredPbr);
            if (ImGui::Checkbox("Use Offscreen HDR", &hdr)) {
                settings.offscreen = hdr;
            }
            ImGui::EndDisabled();
            ImGui::BeginDisabled(!settings.UsesHdr());
            int toneMapping = settings.aces ? 1 : 0;
            if (ImGui::Combo("Tone Mapping", &toneMapping, "None\0ACES Filmic\0")) {
                settings.aces = toneMapping == 1;
            }
            ImGui::SliderFloat("Exposure", &settings.exposure, 0.10F, 4.0F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::EndDisabled();
            ImGui::Checkbox("Wireframe (opaque)", &settings.wireframe);
            DrawShadowControls(settings.shadows, shadowMap, m_previewMode);
            DrawPbrControls(settings.pbr, pbr.Ibl());
            DrawDeferredControls(settings, activeLights, pipeline.TileGrid());
            DrawPostControls(settings, pipeline);

            ImGui::SeparatorText("Buffers");
            const glm::ivec2 extent = pipeline.Size();
            if (renderedOffscreen && pipeline.ColorTexture() && pipeline.DepthPreviewTexture()) {
                ImGui::Text("%d x %d framebuffer pixels", extent.x, extent.y);
                const float available = 0.5F * (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x);
                const float aspect = static_cast<float>(extent.x) / extent.y;
                const float width = std::clamp(155.0F * aspect, 1.0F, std::max(1.0F, available));
                const ImVec2 size{width, width / aspect};
                ImGui::BeginGroup();
                ImGui::TextUnformatted("Color (linear HDR)");
                ImGui::Image(static_cast<ImTextureID>(pipeline.ColorTexture()), size, {0, 1}, {1, 0});
                ImGui::EndGroup();
                ImGui::SameLine();
                ImGui::BeginGroup();
                ImGui::TextUnformatted("Depth (linear distance)");
                ImGui::Image(static_cast<ImTextureID>(pipeline.DepthPreviewTexture()), size, {0, 1}, {1, 0});
                ImGui::EndGroup();
            } else {
                ImGui::TextDisabled(renderedOffscreen ? "Waiting for offscreen buffers..." : "Direct mode");
            }

            ImGui::SeparatorText("GPU timing");
            ImGui::Text("%.1f FPS", ImGui::GetIO().Framerate);
            if (const auto& sample = timer.Latest()) {
                ImGui::SameLine();
                if (sample->shadowLayers > 0) {
                    ImGui::Text("ShadowPass %.3f ms (%d layer%s)", sample->shadow, sample->shadowLayers,
                                sample->shadowLayers == 1 ? "" : "s");
                } else {
                    ImGui::TextDisabled("ShadowPass off");
                }
                ImGui::Text("%s  |  %d lights", PathLabel(sample->path, sample->deferredMode), sample->lightCount);
                if (sample->path == RenderPath::DeferredPbr) {
                    ImGui::Text("Geometry %.3f ms    Tile Cull %.3f ms", sample->opaque, sample->tileCull);
                    ImGui::Text("Deferred Light %.3f ms", sample->deferredLight);
                } else {
                    ImGui::Text("Opaque %.3f ms", sample->opaque);
                }
                ImGui::Text("Skybox %.3f ms    Transparent %.3f ms", sample->skybox, sample->transparent);
                ImGui::Text("SSAO %.3f ms    Bloom %.3f ms", sample->ssao, sample->bloom);
                if (sample->offscreen) {
                    ImGui::Text("Present %.3f ms    Overlay/HUD %.3f ms", sample->present, sample->overlay);
                } else {
                    ImGui::Text("Present n/a    Overlay/HUD %.3f ms", sample->overlay);
                }
                ImGui::Text("Total GPU %.3f ms", sample->total);
                ImGui::SameLine();
                if (ImGui::SmallButton("Copy CSV")) {
                    char csv[420];
                    std::snprintf(csv, sizeof(csv),
                                  "Path,Lights,Shadow,Opaque or Geometry,Tile Cull,SSAO,Deferred Light,Skybox,Transparent,Bloom,Present,Overlay/HUD,Total GPU\n"
                                  "%s,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f",
                                  PathLabel(sample->path, sample->deferredMode), sample->lightCount, sample->shadow,
                                  sample->opaque, sample->path == RenderPath::DeferredPbr ? sample->tileCull : 0.0,
                                  sample->ssao, sample->path == RenderPath::DeferredPbr ? sample->deferredLight : 0.0,
                                  sample->skybox, sample->transparent, sample->bloom,
                                  sample->offscreen ? sample->present : 0.0,
                                  sample->overlay, sample->total);
                    ImGui::SetClipboardText(csv);
                }
            } else {
                ImGui::TextDisabled("Waiting for GPU timestamps...");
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
