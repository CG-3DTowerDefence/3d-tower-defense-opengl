#include "Camera.h"
#include "Deployment.h"
#include "HudLayout.h"
#include "TowerRange.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>

namespace {

int failures = 0;

void Expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

constexpr glm::vec2 kSize{1280.0F, 720.0F};
const std::array<glm::vec2, 4> kMouseSteps{
    glm::vec2{0.0F, -75.0F}, glm::vec2{75.0F, 0.0F},
    glm::vec2{0.0F, 75.0F}, glm::vec2{-75.0F, 0.0F}
};

glm::vec2 Screen(const glm::mat4& vp, glm::vec3 point) {
    const auto clip = vp * glm::vec4{point, 1.0F};
    return (glm::vec2{clip.x, -clip.y} / clip.w * 0.5F + 0.5F) * kSize;
}

std::optional<Facing> Aim(const glm::mat4& vp, const glm::vec3& center, glm::vec2 cursor) {
    return FacingAtCursor(vp, center, 1.0F, cursor, 1280, 720, Facing::West);
}

} // namespace

int main() {
    Game game(Game::kMaxCost);
    Deployment deployment;
    using Stage = DeploymentStage;
    using Result = Game::Placement;
    Expect(deployment.Stage() == Stage::Idle, "starts idle");
    deployment.Select(game, TowerPreset::Line);
    Expect(deployment.Stage() == Stage::HoverGhost, "selecting a card starts hover");
    Expect(deployment.Lock(game, {2, 4}) == Result::WrongHeight &&
           deployment.Stage() == Stage::HoverGhost, "invalid click keeps hover mode");
    Expect(deployment.Lock(game, {1, 4}) == Result::Allowed &&
           deployment.Stage() == Stage::ChoosingDirection && game.Towers().empty(),
           "locking a valid tile keeps a ghost without building");
    deployment.Aim(Facing::East);
    deployment.Back();
    Expect(deployment.Stage() == Stage::HoverGhost && !deployment.Locked(),
           "right click unloads locked cell without deselecting the card");
    deployment.Back();
    Expect(deployment.Stage() == Stage::Idle, "right click in hover cancels the card");
    deployment.Select(game, TowerPreset::Line);
    deployment.Select(game, TowerPreset::Line);
    Expect(deployment.Stage() == Stage::Idle, "clicking the same card deselects");
    deployment.Select(game, TowerPreset::Fan);
    deployment.Lock(game, {2, 4});
    deployment.Cancel();
    Expect(deployment.Stage() == Stage::Idle && !deployment.Locked(), "escape clears the full flow");

    deployment.Select(game, TowerPreset::Fan);
    deployment.Lock(game, {2, 4});
    deployment.Aim(Facing::South);
    const auto result = deployment.Confirm(game);
    Expect(result == Result::Allowed && deployment.Stage() == Stage::Idle &&
           game.Towers().size() == 1, "confirm builds once and clears the selection");
    if (!game.Towers().empty()) {
        const auto& placed = game.Towers().front().placement;
        Expect(placed.preset == TowerPreset::Fan && placed.cell == TileCoord{2, 4} &&
               placed.facing == Facing::South, "placement preserves the ghost position and facing");
    }

    for (const float yaw : {0.0F, 37.0F, 45.0F, 90.0F, 135.0F, 180.0F, 270.0F, 330.0F}) {
        Camera camera;
        camera.SetBounds({-8.0F, -0.25F, -4.0F}, {8.0F, 1.8F, 4.0F});
        camera.SetViewport(1280, 720);
        camera.Orbit(-yaw / 0.28F, -25.0F);
        const auto vp = camera.Projection() * camera.View();
        const glm::vec3 center{0.0F, 1.0F, -0.5F};
        const glm::vec2 screenCenter = Screen(vp, center);
        std::array<std::optional<Facing>, 4> results{};
        for (std::size_t side = 0; side < results.size(); ++side) {
            results[side] = Aim(vp, center, screenCenter + kMouseSteps[side]);
            Expect(results[side].has_value(), "each screen side selects a grid direction");
            if (!results[side]) {
                continue;
            }
            Expect(std::count(results.begin(), results.end(), results[side]) == 1,
                   "screen sides map one-to-one to grid directions");
            const TileCoord step = ForwardStep(*results[side]);
            const auto projected = Screen(vp, center + glm::vec3{step.x, 0.0F, step.z}) - screenCenter;
            Expect(glm::dot(projected, kMouseSteps[side]) > 0.0F,
                   "selected neighbor projects to the correct signed screen side");
        }
        if (yaw == 0.0F) {
            Expect(results[0] == Facing::North && results[1] == Facing::East &&
                   results[2] == Facing::South && results[3] == Facing::West,
                   "unrotated camera matches compass directions");
        }
        if (yaw == 90.0F) {
            Expect(results[0] == Facing::West && results[1] == Facing::North &&
                   results[2] == Facing::East && results[3] == Facing::South,
                   "quarter-turn camera rotates all four screen directions");
        }
        Expect(Aim(vp, center, screenCenter + glm::vec2{4.0F, -3.0F}) == Facing::West,
               "near the projected center retain the previous facing");
    }

    for (const auto size : {glm::ivec2{1280, 720}, glm::ivec2{320, 200}, glm::ivec2{640, 360},
                            glm::ivec2{1920, 1080}, glm::ivec2{740, 1050}}) {
        const auto hud = MakeHudLayout(size.x, size.y);
        const auto& cards = hud.cards;
        for (std::size_t i = 0; i < cards.size(); ++i) {
            const auto r = cards[i];
            Expect(hud.HitCard({r.x + r.width / 2.0F, r.y + r.height / 2.0F}) ==
                   kTowerPresets[i], "resized card hitboxes match rendered layout");
            Expect(r.x >= 0 && r.y >= 0 && r.x + r.width <= size.x && r.y + r.height <= size.y,
                   "card remains inside the window");
        }
        Expect(!hud.HitCard({(cards[0].x + cards[0].width + cards[1].x) * 0.5F, cards[0].y + 2.0F}),
               "gap between cards selects neither");
        Expect(hud.box.x >= cards.back().x + cards.back().width &&
               hud.pad.x >= hud.box.x + hud.box.width && hud.pad.x + hud.pad.width <= size.x,
               "all six cards fit without overlapping");
        Expect(hud.panel.Contains({hud.retreat.x, hud.retreat.y}) &&
               hud.panel.Contains({hud.retreat.x + hud.retreat.width - 1.0F,
                                   hud.retreat.y + hud.retreat.height - 1.0F}),
               "retreat hitbox stays inside the detail panel");
        Expect(hud.cost.y + hud.cost.height <= cards[0].y &&
               hud.panel.y + hud.panel.height <= hud.cost.y, "HUD regions do not overlap");
    }

    // Phase 2C: 全角度 0°–359° 摄像机四向投影与死区回传校验
    for (int deg = 0; deg < 360; ++deg) {
        Camera camera;
        camera.SetBounds({-8.0F, -0.25F, -4.0F}, {8.0F, 1.8F, 4.0F});
        camera.SetViewport(1280, 720);
        camera.Orbit(-static_cast<float>(deg) / 0.28F, -25.0F);
        const glm::mat4 view = camera.View();
        const glm::mat4 vp = camera.Projection() * view;
        const glm::vec3 center{0.0F, 1.0F, -0.5F};
        const glm::vec2 screenCenter = Screen(vp, center);

        std::array<Facing, 4> camBasisDirs{};
        std::array<Facing, 4> cursorDirs{};
        for (std::size_t side = 0; side < kMouseSteps.size(); ++side) {
            camBasisDirs[side] = FacingFromCameraDrag(view, kMouseSteps[side]);
            bool inDeadZone = true;
            const auto aimed = FacingAtCursor(vp, center, 1.0F, screenCenter + kMouseSteps[side],
                                              1280, 720, Facing::West, &inDeadZone);
            Expect(aimed.has_value() && !inDeadZone, "360-degree sweep outside deadzone yields valid facing");
            if (aimed) {
                cursorDirs[side] = *aimed;
                const TileCoord step = ForwardStep(*aimed);
                const glm::vec2 projected = Screen(vp, center + glm::vec3{step.x, 0.0F, step.z}) - screenCenter;
                Expect(glm::dot(projected, kMouseSteps[side]) > 0.0F,
                       "360-degree sweep facing matches screen drag half-plane");
            }
        }
        for (std::size_t side = 0; side < 4; ++side) {
            Expect(std::count(camBasisDirs.begin(), camBasisDirs.end(), camBasisDirs[side]) == 1,
                   "FacingFromCameraDrag is a 1-to-1 bijection across 0..359 deg");
            Expect(std::count(cursorDirs.begin(), cursorDirs.end(), cursorDirs[side]) == 1,
                   "FacingAtCursor is a 1-to-1 bijection across 0..359 deg");
        }
        bool deadFlag = false;
        const auto deadResult = FacingAtCursor(vp, center, 1.0F, screenCenter + glm::vec2{5.0F, -4.0F},
                                               1280, 720, Facing::South, &deadFlag);
        Expect(deadFlag && deadResult == Facing::South, "inside deadzone flags inDeadZone and keeps fallback");
    }

    // Phase 2C: 8 职业 ClassFacingToYaw 局部 -Z 与世界四向 100% 对齐校验
    for (const Facing facing : kFacings) {
        const TileCoord step = ForwardStep(facing);
        const glm::vec3 expected{static_cast<float>(step.x), 0.0F, static_cast<float>(step.z)};
        const glm::mat4 legacyRot = glm::rotate(glm::mat4{1.0F}, FacingToYaw(facing), {0.0F, 1.0F, 0.0F});
        const glm::vec3 legacyFront = glm::vec3(legacyRot * glm::vec4{0.0F, 0.0F, 1.0F, 0.0F});
        Expect(glm::length(legacyFront - expected) < 1.0e-5F, "Legacy FacingToYaw maps +Z to ForwardStep");

        for (int ci = 0; ci < static_cast<int>(td::TowerClass::Count); ++ci) {
            const auto cls = static_cast<td::TowerClass>(ci);
            const float yaw = td::ClassFacingToYaw(cls, facing);
            const glm::mat4 rot = glm::rotate(glm::mat4{1.0F}, yaw, {0.0F, 1.0F, 0.0F});
            const glm::vec3 modelFront = glm::vec3(rot * glm::vec4{0.0F, 0.0F, -1.0F, 0.0F});
            Expect(glm::length(modelFront - expected) < 1.0e-5F,
                   "ClassFacingToYaw maps glTF local -Z front to exact ForwardStep");
        }
    }

    // Phase 2C: 8 职业三态部署闭环校验（Hover -> Invalid -> Lock -> Aim -> Back -> Confirm）
    {
        Game classGame(Game::kMaxCost);
        classGame.SetTowerRuleset(Game::TowerRuleset::Classes8);
        Deployment classDeploy;
        Expect(classDeploy.SelectClass(classGame, td::TowerClass::Sniper) == Result::Allowed &&
               classDeploy.Stage() == Stage::HoverGhost &&
               classDeploy.Class() == td::TowerClass::Sniper,
               "SelectClass enters HoverGhost for Sniper");
        // (1, 4) 是地面格，狙击仅高台可部署
        Expect(classDeploy.Lock(classGame, {1, 4}) == Result::WrongHeight &&
               classDeploy.Stage() == Stage::HoverGhost && !classDeploy.Locked(),
               "invalid class tile stays in HoverGhost");
        // (2, 4) 是高台格，锁定进入 ChoosingDirection
        Expect(classDeploy.Lock(classGame, {2, 4}) == Result::Allowed &&
               classDeploy.Stage() == Stage::ChoosingDirection &&
               classDeploy.Locked().has_value() && classGame.Towers().empty(),
               "valid class tile locks ghost without placing");
        classDeploy.Aim(Facing::West);
        Expect(classDeploy.Locked()->facing == Facing::West, "Aim rotates locked class ghost");
        classDeploy.Back();
        Expect(classDeploy.Stage() == Stage::HoverGhost && !classDeploy.Locked() &&
               classDeploy.Class() == td::TowerClass::Sniper,
               "Back returns from ChoosingDirection to HoverGhost keeping selected class");
        Expect(classDeploy.Lock(classGame, {2, 4}) == Result::Allowed, "re-lock valid tile succeeds");
        classDeploy.Aim(Facing::East);
        Expect(classDeploy.Confirm(classGame) == Result::Allowed &&
               classDeploy.Stage() == Stage::Idle && classGame.Towers().size() == 1,
               "Confirm places m1Combat tower and clears deployment");
        if (!classGame.Towers().empty()) {
            const auto& placed = classGame.Towers().front();
            Expect(placed.m1Combat && placed.cls == td::TowerClass::Sniper &&
                   placed.placement.cell == TileCoord{2, 4} &&
                   placed.placement.facing == Facing::East,
                   "placed m1Combat tower matches ghost class, tile and facing");
        }
    }

    return failures == 0 ? 0 : 1;
}
