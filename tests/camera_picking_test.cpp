#include "Camera.h"
#include "MapGrid.h"
#include "Picking.h"

#include <glm/glm.hpp>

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
        static_cast<float>(height) * 0.5F, width, height);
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

    camera.MoveFocusTarget(glm::vec3(1.0F, 0.0F, 0.0F));
    centerHit = PickScreenCenter(camera, 1280, 720);
    if (centerHit) {
        Expect(NearlyEqual(*centerHit,
                           grid.CellCenter(target) + glm::vec3(1.0F, 0.0F, 0.0F)),
               "聚焦目标可以平移");
    }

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

    if (g_failures == 0) {
        std::cout << "camera_picking_test: OK\n";
        return 0;
    }

    std::cerr << "camera_picking_test: " << g_failures << " failure(s)\n";
    return 1;
}
