#include "RenderingBenchmark.h"

#include "CinematicCamera.h"
#include "Game.h"
#include "SceneRenderer.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <optional>
#include <stdexcept>

namespace {

using Clock = std::chrono::steady_clock;
constexpr int kWarmup = 60;
constexpr int kSamples = 180;
constexpr int kFrames = kWarmup + kSamples;
constexpr float kStep = 1.0F / 60.0F;
constexpr glm::ivec2 kNative{2560, 1494};
constexpr glm::ivec2 kAuto{1309, 764};

enum class Scenario { Frost, Darkness, Tide };

struct Variant {
    std::string_view name;
    QualityPreset preset = QualityPreset::ShowcaseUltra;
    bool autoScale = false;
    bool ablation = false;
    bool dynamic = true;
    DeferredMode mode = DeferredMode::Tiled;
    bool ltc = false;
    int stress = 0;
    bool low = false;
};

constexpr Variant kVariants[]{
    {"legacy", QualityPreset::Legacy},
    {"high_fixed", QualityPreset::HighPerformance},
    {"ultra_fixed"},
    {"high_auto", QualityPreset::HighPerformance, true},
    {"A0", QualityPreset::ShowcaseUltra, false, true, false, DeferredMode::Fullscreen},
    {"A1", QualityPreset::ShowcaseUltra, false, true, true, DeferredMode::Fullscreen},
    {"A2", QualityPreset::ShowcaseUltra, false, true},
    {"A3", QualityPreset::ShowcaseUltra, false, true, true, DeferredMode::Tiled, true},
    {"B1", QualityPreset::ShowcaseUltra, false, true, true, DeferredMode::Fullscreen, false, 96},
    {"B2", QualityPreset::ShowcaseUltra, false, true, true, DeferredMode::Tiled, false, 96},
    {"B3", QualityPreset::ShowcaseUltra, false, true, true, DeferredMode::Fullscreen, false, 256},
    {"B4", QualityPreset::ShowcaseUltra, false, true, true, DeferredMode::Tiled, false, 256},
    {"B3_low", QualityPreset::ShowcaseUltra, false, true, true, DeferredMode::Fullscreen, false, 256, true},
    {"B4_low", QualityPreset::ShowcaseUltra, false, true, true, DeferredMode::Tiled, false, 256, true},
};

Scenario SelectScenario(std::string_view value) {
    if (value == "frost_combat") return Scenario::Frost;
    if (value == "darkness_spotlights") return Scenario::Darkness;
    if (value == "tide_low_glide") return Scenario::Tide;
    throw std::invalid_argument("Unknown Step 17 scenario.");
}

const Variant& SelectVariant(std::string_view value) {
    for (const auto& variant : kVariants) {
        if (variant.name == value) return variant;
    }
    throw std::invalid_argument("Unknown Step 17 variant.");
}

glm::ivec2 FramebufferSize(GLFWwindow* window) {
    glm::ivec2 size{};
    glfwGetFramebufferSize(window, &size.x, &size.y);
    return size;
}

void PrepareWindow(GLFWwindow* window) {
    glfwSwapInterval(0);
    glfwMaximizeWindow(window);
    const auto timeout = Clock::now() + std::chrono::seconds{3};
    while (FramebufferSize(window) != kNative && Clock::now() < timeout) {
        glfwWaitEventsTimeout(0.02);
    }
    if (FramebufferSize(window) != kNative) {
        throw std::runtime_error("Step 17 requires a maximized 2560x1494 framebuffer.");
    }
}

void BuildScene(Game& game, Scenario scenario) {
    game.ForceEnvironment(EnvironmentState::Normal);
    // The same placement fixture is used for all variants. Frost is applied
    // between the two groups so exactly the second group has ice shells.
    const std::array<TowerPlacement, 5> early{{
        {{7, 5}, TowerPreset::Line, Facing::North},
        {{2, 4}, TowerPreset::Fan, Facing::South},
        {{1, 4}, TowerPreset::Push, Facing::South},
        {{1, 7}, TowerPreset::Pull, Facing::North},
        {{3, 5}, TowerPreset::Slow, Facing::West},
    }};
    for (const auto& tower : early) game.PlaceTower(tower);
    if (scenario == Scenario::Frost) game.ForceEnvironment(EnvironmentState::Freeze);
    for (const TileCoord cell : {TileCoord{3, 4}, {4, 4}, {4, 3}, {5, 5}, {5, 4}, {6, 2}}) {
        game.PlaceTower({cell, TowerPreset::Line, Facing::West});
    }
    const auto frozen = std::count_if(game.Towers().begin(), game.Towers().end(),
                                      [](const auto& tower) { return tower.IsFrozen(); });
    if (game.Towers().size() != 10 || (scenario == Scenario::Frost && frozen != 5)) {
        throw std::runtime_error("Step 17 tower fixture did not produce the expected ten towers / five ice shells.");
    }

    if (scenario == Scenario::Darkness) game.ForceEnvironment(EnvironmentState::Darkness);
    if (scenario == Scenario::Tide) game.ForceEnvironment(EnvironmentState::Tide, TideDirection::Rising);
    game.StartWave();
    const int preroll = scenario == Scenario::Tide ? 165 : 85;
    for (int frame = 0; frame < preroll; ++frame) game.Update(kStep);
}

struct QueueSlot {
    GLsync fence = nullptr;
    ~QueueSlot() { if (fence) glDeleteSync(fence); }
    void Wait() {
        if (!fence) return;
        const GLenum result = glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, 5'000'000'000ULL);
        if (result != GL_ALREADY_SIGNALED && result != GL_CONDITION_SATISFIED) {
            throw std::runtime_error("Step 17 GPU queue admission timed out.");
        }
        glDeleteSync(fence);
        fence = nullptr;
    }
    void Submit() {
        fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        if (!fence) throw std::runtime_error("Step 17 could not create a GPU fence.");
    }
};

struct ReplayState {
    std::uint64_t fingerprint;
    std::size_t towers;
    std::size_t frozen;
    std::size_t enemies;
    std::size_t projectiles;
    int resonance;
    float waterHeight;
    glm::vec3 eye;
};

ReplayState Observe(const Game& game, const Camera& camera) {
    ReplayState state{14695981039346656037ULL, game.Towers().size(), 0,
                      game.Enemies().size(), game.Projectiles().size(), 0,
                      game.GetEnvironment().WaterHeight(), camera.Position()};
    const auto word = [&](std::uint32_t value) {
        state.fingerprint = (state.fingerprint ^ value) * 1099511628211ULL;
    };
    const auto scalar = [&](float value) {
        std::uint32_t bits;
        std::memcpy(&bits, &value, sizeof(bits));
        word(bits);
    };
    const auto position = [&](glm::vec3 p) { scalar(p.x); scalar(p.y); scalar(p.z); };
    const auto& env = game.GetEnvironment();
    word(static_cast<std::uint32_t>(env.State()));
    scalar(env.AnimationTime());
    scalar(env.WaterHeight());
    word(static_cast<std::uint32_t>(game.BaseHealth()));
    word(static_cast<std::uint32_t>(game.Kills()));
    for (const auto& tower : game.Towers()) {
        word(static_cast<std::uint32_t>(tower.placement.cell.x));
        word(static_cast<std::uint32_t>(tower.placement.cell.z));
        word(static_cast<std::uint32_t>(tower.placement.preset));
        word(static_cast<std::uint32_t>(tower.placement.facing));
        word(static_cast<std::uint32_t>(tower.health));
        state.frozen += tower.IsFrozen() ? 1U : 0U;
    }
    for (const auto& enemy : game.Enemies()) {
        word(enemy.id);
        word(static_cast<std::uint32_t>(enemy.health));
        position(enemy.position);
    }
    for (const auto& projectile : game.Projectiles()) {
        word(projectile.targetId);
        position(projectile.position);
    }
    for (int z = 0; z < game.Grid().CellsZ(); ++z) {
        for (int x = 0; x < game.Grid().CellsX(); ++x) {
            const TileCoord cell{x, z};
            if (game.ResonanceAt(cell).nextSpread && !game.IsResonanceSuppressed(cell)) {
                ++state.resonance;
                word(static_cast<std::uint32_t>(z * game.Grid().CellsX() + x));
            }
        }
    }
    return state;
}

struct FrameResult {
    ReplayState state{};
    double cpuUpdate = 0.0;
    double cpuSubmit = 0.0;
    double wall = 0.0;
    double queueWait = 0.0;
    double swap = 0.0;
    int vfxParticles = 0;
    int vfxEffects = 0;
    int spotSlots = 0;
    std::optional<GpuTimer::Sample> gpu;
};

constexpr std::pair<const char*, double GpuTimer::Sample::*> kGpuFields[]{
    {"TotalGPU", &GpuTimer::Sample::total},
    {"Shadow", &GpuTimer::Sample::shadow}, {"SpotShadow", &GpuTimer::Sample::spotShadow},
    {"Geometry", &GpuTimer::Sample::opaque}, {"HiZBuild", &GpuTimer::Sample::hizBuild},
    {"GpuCull", &GpuTimer::Sample::gpuCull}, {"Decal", &GpuTimer::Sample::decal},
    {"SSAO", &GpuTimer::Sample::ssao}, {"TileCull", &GpuTimer::Sample::tileCull},
    {"DeferredLight", &GpuTimer::Sample::deferredLight}, {"VxgiInject", &GpuTimer::Sample::vxgiInject},
    {"VxgiTrace", &GpuTimer::Sample::vxgiTrace}, {"SSR", &GpuTimer::Sample::ssr},
    {"FluidSim", &GpuTimer::Sample::fluidSim}, {"Water", &GpuTimer::Sample::water},
    {"VfxCompute", &GpuTimer::Sample::vfxCompute}, {"Wboit", &GpuTimer::Sample::wboit},
    {"Volumetric", &GpuTimer::Sample::volumetric}, {"Cloud", &GpuTimer::Sample::clouds},
    {"DoF", &GpuTimer::Sample::dof}, {"TAA", &GpuTimer::Sample::taa},
    {"MotionBlur", &GpuTimer::Sample::motionBlur}, {"AutoExposure", &GpuTimer::Sample::autoExposure},
    {"Bloom", &GpuTimer::Sample::bloom}, {"Present", &GpuTimer::Sample::present},
    {"Atmosphere", &GpuTimer::Sample::atmosphere}, {"Skybox", &GpuTimer::Sample::skybox},
    {"ParticlesCompute", &GpuTimer::Sample::particleCompute}, {"ParticlesDraw", &GpuTimer::Sample::particleDraw},
    {"Transparent", &GpuTimer::Sample::transparent}, {"Overlay", &GpuTimer::Sample::overlay},
};

double Milliseconds(Clock::time_point from, Clock::time_point to) {
    return std::chrono::duration<double, std::milli>(to - from).count();
}

void WriteFrames(std::ostream& out, const std::array<FrameResult, kSamples>& frames, glm::ivec2 renderSize) {
    out << "frame,windowW,windowH,renderW,renderH,stateHash,towers,frozen,enemies,projectiles,resonance,waterHeight,"
           "eyeX,eyeY,eyeZ,lights,ltcLights,spotSlots,vfxParticles,vfxEffects,"
           "FPS,CPU,CPUUpdate,CPUSubmit,Frame,QueueWait,Swap";
    for (const auto& field : kGpuFields) out << ',' << field.first;
    out << '\n' << std::fixed << std::setprecision(7);
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const auto& f = frames[i];
        if (!f.gpu) throw std::runtime_error("Step 17 lost a GPU timestamp frame.");
        const auto& s = f.state;
        out << i + kWarmup + 1 << ',' << kNative.x << ',' << kNative.y << ','
            << renderSize.x << ',' << renderSize.y << ',' << s.fingerprint << ','
            << s.towers << ',' << s.frozen << ',' << s.enemies << ',' << s.projectiles << ',' << s.resonance << ',' << s.waterHeight << ','
            << s.eye.x << ',' << s.eye.y << ',' << s.eye.z << ',' << f.gpu->lightCount << ','
            << f.gpu->ltcLights << ',' << f.spotSlots << ',' << f.vfxParticles << ',' << f.vfxEffects << ','
            << 1000.0 / f.wall << ',' << f.cpuUpdate + f.cpuSubmit << ',' << f.cpuUpdate << ','
            << f.cpuSubmit << ',' << f.wall << ',' << f.queueWait << ',' << f.swap;
        for (const auto& field : kGpuFields) out << ',' << (*f.gpu).*(field.second);
        out << '\n';
    }
}

} // namespace

void RunRenderingBenchmark(GLFWwindow* window, const std::filesystem::path& shaders,
                           const std::filesystem::path& hdr, std::string_view scenarioName,
                           std::string_view variantName, const std::filesystem::path& output, bool histogram) {
    const auto scenario = SelectScenario(scenarioName);
    const auto& variant = SelectVariant(variantName);
    if ((variant.ablation && scenario != Scenario::Darkness) || (histogram && !variant.ablation)) {
        throw std::invalid_argument("Step 17 ablation and tile diagnostics require the darkness scenario.");
    }
    PrepareWindow(window);
    const glm::ivec2 expectedSize = variant.autoScale ? kAuto : kNative;
    int windowWidth = 0, windowHeight = 0;
    glfwGetWindowSize(window, &windowWidth, &windowHeight);

    Game game(Game::kMaxCost);
    BuildScene(game, scenario);
    const Deployment deployment;
    const HudLayout hud = MakeHudLayout(windowWidth, windowHeight);
    Camera camera;
    camera.SetViewport(kNative.x, kNative.y);
    CinematicCamera cinematic;
    CinematicControls controls;
    if (scenario == Scenario::Tide) {
        camera.SetCinematicPose({-5.4F, 2.65F, 5.4F}, {-2.0F, 0.45F, -0.10F}, 0.38F);
        controls.speed = 0.55F;
        cinematic.Toggle(camera);
    } else if (scenario == Scenario::Frost) {
        camera.SetCinematicPose({-5.1F, 7.1F, 6.8F}, {-3.7F, 0.45F, 0.85F}, 0.85F);
    } else if (variant.low) {
        camera.SetCinematicPose({-7.5F, 1.65F, 2.9F}, {0.4F, 0.45F, -0.4F}, 0.0F);
    } else {
        camera.SetCinematicPose({-1.0F, 9.3F, 9.7F}, {-2.15F, 0.35F, 0.4F}, 0.0F);
    }

    RenderSettings settings;
    ApplyQualityPreset(settings, variant.preset);
    settings.autoRenderScale = variant.autoScale;
    settings.renderScale = 1.0F;
    if (scenario == Scenario::Tide) settings.shadows.elevation = 10.0F;
    if (variant.ablation) {
        settings.lights.enabled = variant.dynamic;
        settings.lights.extra = variant.stress;
        settings.ltc.enabled = variant.ltc;
        // Fullscreen timings remain free of the tile dispatch. The diagnostic
        // replay runs the exact tiled classifier for the same frame and lights.
        settings.deferredMode = histogram ? DeferredMode::Tiled : variant.mode;
    }

    SceneRenderer renderer(shaders, hdr, game.Grid());
    GpuTimer timer;
    std::array<FrameResult, kSamples> frames{};
    std::array<QueueSlot, 2> queue;
    const auto recordGpu = [&](const GpuTimer::Sample& sample) {
        if (sample.sequence > kWarmup && sample.sequence <= kFrames) {
            auto& slot = frames[static_cast<std::size_t>(sample.sequence - kWarmup - 1)];
            if (slot.gpu) throw std::runtime_error("Duplicate Step 17 GPU timestamp frame.");
            slot.gpu = sample;
        }
    };
    glFinish();
    for (int frame = 0; frame < kFrames; ++frame) {
        const auto frameStart = Clock::now();
        glfwPollEvents();
        if (glfwWindowShouldClose(window) || glfwGetWindowAttrib(window, GLFW_ICONIFIED) ||
            FramebufferSize(window) != kNative) {
            throw std::runtime_error("Step 17 aborted because the benchmark window changed.");
        }
        auto& queueSlot = queue[static_cast<std::size_t>(frame) % queue.size()];
        const auto queueStart = Clock::now();
        queueSlot.Wait();
        const auto queueEnd = Clock::now();
        timer.Poll(recordGpu, frame >= 2 ? static_cast<std::uint64_t>(frame - 1) : 0);

        const auto updateStart = Clock::now();
        if (scenario == Scenario::Tide && frame == 120) {
            game.ForceEnvironment(EnvironmentState::Tide, TideDirection::Ebbing);
        }
        game.Update(kStep);
        cinematic.Update(camera, kStep, game.IsPaused(), controls);
        const auto submitStart = Clock::now();
        settings.collectTileHistogram = histogram && frame >= kWarmup;
        renderer.Draw(game, camera, deployment, std::nullopt, hud, {-1, -1}, windowWidth, windowHeight,
                      kNative, false, BeatFrame{}, settings, false, kStep, timer);
        timer.End();
        const auto submitEnd = Clock::now();
        queueSlot.Submit();
        const auto swapStart = Clock::now();
        glfwSwapBuffers(window);
        const auto frameEnd = Clock::now();
        if (renderer.Pipeline().Size() != expectedSize) {
            throw std::runtime_error("Step 17 internal render size did not match the case.");
        }
        if (frame >= kWarmup) {
            auto& result = frames[static_cast<std::size_t>(frame - kWarmup)];
            result.cpuUpdate = Milliseconds(updateStart, submitStart);
            result.cpuSubmit = Milliseconds(submitStart, submitEnd);
            result.wall = Milliseconds(frameStart, frameEnd);
            result.queueWait = Milliseconds(queueStart, queueEnd);
            result.swap = Milliseconds(swapStart, frameEnd);
            result.state = Observe(game, camera);
            result.vfxParticles = renderer.ActiveVfxParticles();
            result.vfxEffects = renderer.ActiveVfxEffects();
            result.spotSlots = renderer.SpotShadows().ActiveSlotCount();
        }
    }
    for (auto& slot : queue) slot.Wait();
    timer.Poll(recordGpu, kFrames);
    std::ofstream out(output);
    if (!out) throw std::runtime_error("Cannot open Step 17 output.");
    if (histogram) {
        const auto bins = renderer.Pipeline().ReadTileHistogram();
        std::uint64_t replay = 14695981039346656037ULL;
        for (const auto& frame : frames) {
            replay = (replay ^ frame.state.fingerprint) * 1099511628211ULL;
        }
        out << "count,allTiles,foregroundTiles,deepTiles,deepAndCrowdedTiles,replayHash\n";
        constexpr auto n = TileLights::kHistogramBins;
        for (int i = 0; i < n; ++i) {
            const auto bin = static_cast<std::size_t>(i);
            out << i << ',' << bins[bin] << ',' << bins[n + bin] << ','
                << (i == 0 ? bins[2*n] : 0U) << ',' << (i == 0 ? bins[2*n + 1] : 0U) << ',';
            if (i == 0) out << replay;
            out << '\n';
        }
    } else {
        WriteFrames(out, frames, expectedSize);
    }
    out.flush();
    if (!out) throw std::runtime_error("Failed to write Step 17 output.");
}
