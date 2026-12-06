#include "BeatAnimation.h"
#include "Camera.h"
#include "MapGrid.h"
#include "Picking.h"

#include <glm/glm.hpp>

#include <cmath>
#include <iostream>
#include <optional>

namespace {

int g_failures = 0;

void Expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++g_failures;
    }
}

bool NearlyEqual(const glm::vec3& a, const glm::vec3& b,
                 float epsilon = 1.0e-3F) {
    return glm::length(a - b) <= epsilon;
}

std::optional<glm::vec3> PickScreenCenter(const Camera& camera, int width,
                                          int height) {
    const Ray ray = BuildRayFromScreen(
        camera, static_cast<float>(width) * 0.5F,
        static_cast<float>(height) * 0.5F, width, height, width, height);
    return IntersectGroundPlane(ray, 0.0F);
}

} // namespace

int main() {
    const MapGrid grid(16, 8, 1.0F);
    Expect(NearlyEqual(grid.Min(), glm::vec3(-8.0F, 0.0F, -4.0F)),
           "地图最小角");
    Expect(NearlyEqual(grid.Max(), glm::vec3(8.0F, 0.0F, 4.0F)),
           "地图最大角");
    Expect(NearlyEqual(grid.CellCenter(TileCoord{0, 0}),
                       glm::vec3(-7.5F, 0.0F, -3.5F)),
           "左下格中心");
    Expect(NearlyEqual(grid.CellCenter(TileCoord{15, 7}),
                       glm::vec3(7.5F, 0.0F, 3.5F)),
           "右上格中心");
    Expect(grid.WorldToCell(glm::vec3(-8.0F, 0.0F, -4.0F)).has_value(),
           "最小角属于地图内");
    Expect(!grid.WorldToCell(glm::vec3(8.0F, 0.0F, 4.0F)).has_value(),
           "最大角属于地图外");

    Camera camera;
    camera.SetBounds(grid.Min(), grid.Max());
    camera.SetViewport(1280, 720);
    Expect(camera.GetMode() == Camera::Mode::Overview, "初始为全景");
    const glm::vec3 overviewPosition = camera.Position();

    std::optional<glm::vec3> centerHit = PickScreenCenter(camera, 1280, 720);
    Expect(centerHit.has_value(), "屏幕中心射线命中地面");
    if (centerHit) {
        Expect(NearlyEqual(*centerHit, glm::vec3(0.0F, 0.0F, 0.0F)),
               "全景时屏幕中心对准地图中心");
    }

    const TileCoord target{3, 2};
    camera.FocusOn(grid.CellCenter(target));
    Expect(camera.GetMode() == Camera::Mode::Focusing, "开始推近");
    camera.Update(0.1F);
    Expect(camera.IsAnimating(), "推近过程中处于动画状态");
    camera.Update(0.4F);
    Expect(camera.GetMode() == Camera::Mode::Focused, "推近结束");

    centerHit = PickScreenCenter(camera, 1280, 720);
    Expect(centerHit.has_value(), "聚焦时屏幕中心射线命中地面");
    if (centerHit) {
        Expect(NearlyEqual(*centerHit, grid.CellCenter(target)),
               "聚焦后屏幕中心对准目标格");
    }

    const TileCoord nextTarget{5, 2};
    const glm::vec3 focusedPosition = camera.Position();
    camera.FocusOn(grid.CellCenter(nextTarget));
    Expect(NearlyEqual(camera.Position(), focusedPosition), "switching towers starts from the actual camera pose");
    camera.Update(0.12F);
    Expect(camera.GetMode() == Camera::Mode::Focusing &&
           std::abs(camera.Position().y - focusedPosition.y) < 0.001F &&
           camera.Position().x > focusedPosition.x, "focus switches laterally without pulling back");
    camera.SetViewport(960, 540);
    camera.Update(0.4F);
    centerHit = PickScreenCenter(camera, 960, 540);
    Expect(centerHit && NearlyEqual(*centerHit, grid.CellCenter(nextTarget)),
           "resizing during a focus switch preserves the target");
    camera.Zoom(0.15F);
    Expect(camera.GetMode() == Camera::Mode::Manual, "manual zoom interrupts focus without locking the camera");
    camera.SetViewport(1280, 720);

    camera.ReturnToOverview();
    Expect(camera.GetMode() == Camera::Mode::Returning, "开始退回");
    camera.Update(0.4F);
    Expect(camera.GetMode() == Camera::Mode::Overview, "退回结束");

    centerHit = PickScreenCenter(camera, 1280, 720);
    if (centerHit) {
        Expect(NearlyEqual(*centerHit, glm::vec3(0.0F, 0.0F, 0.0F)),
               "退回后重新对准地图中心");
    }
    Expect(NearlyEqual(camera.Position(), overviewPosition),
           "退回后相机位置与推近前完全一致");

    // 动画中途取消：从当前姿态继续退回，不回到起点。
    camera.FocusOn(grid.CellCenter(TileCoord{10, 6}));
    camera.Update(0.1F);
    camera.ReturnToOverview();
    Expect(camera.GetMode() == Camera::Mode::Returning, "推近中途取消");
    camera.Update(0.4F);
    Expect(camera.GetMode() == Camera::Mode::Overview, "取消后退回结束");
    Expect(NearlyEqual(camera.Position(), overviewPosition),
           "取消后退回同一全景位置");

    camera.Pan(1.0F, 0.0F, 0.25F);
    Expect(camera.GetMode() == Camera::Mode::Manual && camera.Position().x > overviewPosition.x,
           "manual pan moves the camera horizontally");
    const glm::vec3 panned = camera.Position();
    camera.SetViewport(1024, 768);
    Expect(NearlyEqual(camera.Position(), panned), "resize preserves a manual pose");
    camera.Zoom(0.3F);
    Expect(camera.Position().y < panned.y, "zoom in reduces distance");
    const glm::vec3 zoomed = camera.Position();
    camera.Orbit(100.0F, 1000.0F);
    Expect(!NearlyEqual(camera.Position(), zoomed), "drag changes camera angle");
    auto rotatedHit = PickScreenCenter(camera, 1024, 768);
    Expect(rotatedHit.has_value(), "extreme drag keeps a valid downward view");
    camera.ReturnToOverview();
    camera.Update(1.0F);
    Expect(camera.GetMode() == Camera::Mode::Overview, "manual view returns to overview");
    for (const int width : {1280, 1024, 400}) {
        camera.SetViewport(width, 720);
        const glm::mat4 viewProjection = camera.Projection() * camera.View();
        const glm::vec3 min = grid.Min();
        const glm::vec3 max = grid.Max();
        for (const float x : {min.x, max.x}) {
            for (const float z : {min.z, max.z}) {
                const glm::vec4 clip = viewProjection * glm::vec4{x, 0.0F, z, 1.0F};
                Expect(clip.w > 0.0F && std::abs(clip.x / clip.w) < 1.0F &&
                       std::abs(clip.y / clip.w) < 1.0F,
                       "overview fits map corners across aspect ratios");
            }
        }
    }

    MapGrid raisedGrid(3, 1, 1.0F);
    raisedGrid.SetTile({1, 0}, {TileKind::Build, 1.0F});
    const auto groundTile = PickTile({{-1.0F, 2.0F, 0.0F}, {0.0F, -1.0F, 0.0F}}, raisedGrid);
    Expect(groundTile == TileCoord{0, 0}, "vertical ray hits ground tile");
    const Ray across{{-2.0F, 1.40F, 0.0F}, glm::normalize(glm::vec3{1.0F, -0.40F, 0.0F})};
    Expect(PickTile(across, raisedGrid) == TileCoord{1, 0},
           "raised tile side occludes the ground behind it");
    Expect(!PickTile({{0.5F, 2.0F, 0.0F}, {0.0F, -1.0F, 0.0F}}, raisedGrid),
           "ray through a gap selects no tile");

    BeatFrame beat;
    beat.strength = 1.0F;
    beat.offsetSeconds = 0.25;
    beat.songSeconds = beat.offsetSeconds;
    const auto compressed = BeatDeformation(beat, 0.0F);
    const auto stretched = BeatDeformation(beat, 0.5F);
    const auto middle = BeatDeformation(beat, 0.25F);
    Expect(compressed[1][1] < 0.60F && stretched[1][1] > 1.26F &&
           middle[1][1] > 0.99F && middle[1][1] < 1.01F,
           "beat timing and phase offset very strongly squash and stretch the body");
    for (const auto& pose : {compressed, stretched, middle}) {
        Expect(pose[1][0] == 0.0F && pose[0][1] == 0.0F &&
               pose[0][2] == 0.0F && pose[1][2] == 0.0F &&
               pose[2][0] == 0.0F && pose[2][1] == 0.0F,
               "beat pose does not lean or shear sideways");
        Expect(pose[3][0] == 0.0F && pose[3][1] == 0.0F && pose[3][2] == 0.0F,
               "beat pose stays in place instead of translating");
        Expect(std::abs(glm::determinant(pose) - 1.0F) < 0.0001F,
               "each beat pose preserves volume");
        Expect((pose * glm::vec4{0.35F, 0.0F, -0.35F, 1.0F}).y == 0.0F &&
               pose * glm::vec4{0.0F, 0.0F, 0.0F, 1.0F} == glm::vec4{0.0F, 0.0F, 0.0F, 1.0F},
               "the base center and edge stay on the ground");
    }
    beat.strength = 0.0F;
    Expect(BeatDeformation(beat, 0.37F) == glm::mat4{1.0F}, "zero blend restores the exact original model");

    if (g_failures == 0) {
        std::cout << "camera_picking_test: OK\n";
        return 0;
    }

    std::cerr << "camera_picking_test: " << g_failures << " failure(s)\n";
    return 1;
}
