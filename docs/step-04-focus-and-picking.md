# 第 4 步：格子拾取与聚焦相机

> 注：第 5 步加入了防御塔拖动放置，空闲时点击聚焦已被移除；本文是第 4 步的历史讲解，最新交互见[第 5 步](step-05-tower-placement.md)。

## 这一步要看到什么

- 鼠标在网格上移动时，指向的格子出现半透明琥珀色高亮；
- 全景下左键点击地图内某格，相机用约 0.35 秒平滑推近到该格中心；
- 聚焦后，左键、右键或 `Esc` 都会退回全景；
- 推近进行到一半时按右键或 `Esc`，相机会从当前姿态继续退回，不会跳回起点；
- 退回后的全景取景与推近前完全一致；
- 鼠标移出地图时高亮消失；
- 改变窗口大小时，全景仍然保持 90% 的占屏适配。

## 操作表

| 输入 | 全景 | 聚焦 / 过渡 |
|---|---|---|
| 鼠标移动 | 高亮指向的格子 | 高亮指向的格子（使用当前帧相机矩阵） |
| 左键 | 推近到悬停格 | 退回全景（仅在已聚焦时） |
| 右键 / `Esc` | 不做任何事 | 退回全景 |

过渡进行中左键被忽略，右键和 `Esc` 仍然可以打断。这是为了给后续“确认放置”留出空间：真正接入塔系统后，左键会先放置塔，再自动退回。

## 新概念

### 1. 从屏幕坐标构造世界射线

鼠标位置本身不能直接和 3D 世界求交，需要先变成一条射线：

```text
窗口逻辑坐标 → 帧缓冲像素 → NDC（-1 到 1）
NDC 近点/远点 → 乘 inverse(Projection × View) → 世界空间近点/远点
ray = 近点 + t × normalize(远点 - 近点)
```

几个容易错的点：

- **高 DPI**：GLFW 的光标坐标是窗口逻辑坐标，而帧缓冲可能是 1.5 倍或 2 倍像素，必须先按 `framebuffer / window` 缩放；
- **Y 轴方向**：GLFW 原点在左上，OpenGL NDC 原点在中间且 Y 向上，所以 `ndcY = 1 - 2 * pixelY / height`；
- **近点和远点**：NDC 的 z 分别是 `-1` 和 `1`，两点都要除以齐次坐标的 `w` 才回到三维空间。

### 2. 射线与水平面求交

当前地面是一个平面 `y = 0`：

```text
t = (planeY - ray.origin.y) / ray.direction.y
hit = ray.origin + ray.direction * t
```

`t <= 0` 表示交点在相机背后；`direction.y` 接近 0 表示射线与地面平行，两者都返回空。

这个函数就是地形接入前的临时实现。以后做高度图时，只需要把 `IntersectGroundPlane` 替换成沿射线步进或二分求交，`main.cpp` 的上层逻辑不用改。

### 3. 世界点转格子

地图以原点为中心，1 格 = 1 世界单位：

```text
cellX = floor((point.x - min.x) / tileSize)
cellZ = floor((point.z - min.z) / tileSize)
```

再检查索引是否落在 `[0, cellsX)` 和 `[0, cellsZ)` 内。注意最大边界属于地图外：`x == max.x` 时不产生格子，这样相邻两次点击不会落到同一格。

### 4. 相机状态机

相机现在有四个状态：

| 状态 | 含义 | target | distance |
|---|---|---|---|
| `Overview` | 全景 | 地图中心 | `FitDistance()` 算出的值 |
| `Focusing` | 正在推近 | 插值中 | 插值中 |
| `Focused` | 已聚焦 | 目标格中心 | `kFocusDistance = 6` |
| `Returning` | 正在退回 | 插值中 | 插值中 |

姿态仍然只有两个量：`target` 和 `distance`。俯仰角、偏航角、FOV 不变，所以过渡期间不会出现旋转或万向节问题。

过渡使用 `smoothstep` 缓动：

```text
s = t² (3 - 2t)
pose = mix(startPose, endPose, s)
```

关键行为：

- `FocusOn` 把**当前**姿态记为 `startPose`，目标格中心 + 6 米记为 `endPose`；
- `ReturnToOverview` 同样把当前姿态记为 `startPose`，所以推近中途取消也能从当前位置接着走；
- 退回的终点不是写死的值，而是每次重新调用 `OverviewPose()` 算出来的，保证窗口尺寸变化后仍然精确回到新的全景；
- 过渡结束时直接把姿态设为 `endPose`，避免浮点插值留下微小误差。

### 5. 为什么拾取要用当前帧的相机矩阵

推近过程中相机在动。如果用目标姿态的矩阵去算射线，鼠标位置对应的格子会在动画中途突然改变，高亮看起来像在跳。

正确做法是每帧都用 `camera.Projection() * camera.View()` 的当前值。这样高亮始终跟着鼠标，即使相机正在移动。

### 6. 高亮格子的渲染

高亮是一个 1×1 的四边形，平铺在格子上方 `y = 0.02`：

- 抬高 0.02 是为了避免和 `y = 0` 的网格线发生 z-fighting；
- 片元着色器新增 `uniform float uAlpha`，网格和立方体用 1.0，高亮用 0.35；
- 高亮绘制前开启混合，绘制后关闭：

```cpp
glEnable(GL_BLEND);
glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
```

高亮最后绘制，且深度测试仍然开启，所以它不会盖住立方体等更近的物体。

## 代码结构

| 文件 | 职责 |
|---|---|
| [`src/MapGrid.h`](../src/MapGrid.h) / [`src/MapGrid.cpp`](../src/MapGrid.cpp) | 地图尺寸、包围盒、格子中心、世界点转格子 |
| [`src/Picking.h`](../src/Picking.h) / [`src/Picking.cpp`](../src/Picking.cpp) | 屏幕坐标转射线、射线与地面求交 |
| [`src/Camera.h`](../src/Camera.h) / [`src/Camera.cpp`](../src/Camera.cpp) | 四状态相机、两种姿态、平滑过渡和可打断逻辑 |
| [`src/main.cpp`](../src/main.cpp) | 每帧拾取、输入边沿检测、更新相机、绘制高亮 |
| [`src/Primitives.cpp`](../src/Primitives.cpp) | 新增 `CreateCellHighlightMesh` |
| [`assets/shaders/mesh.frag`](../assets/shaders/mesh.frag) | 新增 `uAlpha` uniform |
| [`tests/camera_picking_test.cpp`](../tests/camera_picking_test.cpp) | 无窗口测试：格子换算、射线拾取、聚焦/退回/打断 |

## main.cpp 分块讲解

### 1. 地图与资源（第 80–89 行）

| 行 | 代码 | 作用 |
|---|---|---|
| 80 | `MapGrid mapGrid(16, 8, 1.0F)` | 地图尺寸和单格大小集中在这里，相机包围盒和网格生成都从它取值。 |
| 82–83 | `Camera` + `SetBounds` | 初始为全景姿态。 |
| 86–87 | `CreateGridMesh` | 用 `mapGrid` 的尺寸生成网格线。 |
| 88 | `CreateCubeMesh(1.0F)` | 保留第 3 步的参考立方体。 |
| 89 | `CreateCellHighlightMesh` | 生成单个格子的高亮面。 |

### 2. 输入边沿状态（第 94–97 行）

| 行 | 代码 | 作用 |
|---|---|---|
| 94 | `previousTime` | 计算每帧 `deltaSeconds`。 |
| 95–97 | 三个 `previous...Down` | 记录上一帧的鼠标/键盘状态，用来识别“按下的那一瞬间”。 |

如果直接判断 `glfwGetMouseButton(...) == GLFW_PRESS`，按住左键会每帧触发一次聚焦，所以必须做边沿检测。

### 3. 时间与相机更新（第 102–113 行）

| 行 | 代码 | 作用 |
|---|---|---|
| 102–105 | `deltaSeconds` | 限制单帧最大 0.1 秒，避免窗口拖动或断点后动画瞬移。 |
| 112 | `SetViewport` | 更新宽高比；全景状态下重算适配距离。 |
| 113 | `Update` | 推进聚焦/退回过渡。 |

### 4. 拾取（第 115–128 行）

| 行 | 代码 | 作用 |
|---|---|---|
| 116–118 | `glfwGetCursorPos` | 读取窗口逻辑坐标。 |
| 119–121 | `BuildRayFromScreen` | 换算像素、NDC、世界射线。 |
| 122–123 | `IntersectGroundPlane` | 与 `y = 0` 求交。 |
| 125–128 | `WorldToCell` | 转成格子；鼠标在地图外时为空。 |

### 5. 输入处理（第 130–152 行）

| 行 | 代码 | 作用 |
|---|---|---|
| 137–144 | 左键边沿 | 全景且悬停到格子时 `FocusOn`；已聚焦时 `ReturnToOverview`。 |
| 145–148 | 右键 / `Esc` 边沿 | 任何时候尝试退回；全景或已在退回时由相机内部忽略。 |
| 150–152 | 保存状态 | 供下一帧做边沿检测。 |

### 6. 绘制（第 154–183 行）

| 行 | 代码 | 作用 |
|---|---|---|
| 154 | `Projection() * View()` | 用当前（可能正在动画的）相机算矩阵。 |
| 158–160 | 激活着色器 + `uAlpha = 1` | 网格和立方体完全不透明。 |
| 162–169 | 网格、立方体 | 和上一步相同。 |
| 171–183 | 高亮 | 开启混合、透明度设为 0.35、平移到悬停格上方 0.02，再关闭混合。 |

## 相机状态机的实现

- `FocusOn`（[`Camera.cpp`](../src/Camera.cpp)）：记录当前姿态，设置目标格和 `kFocusDistance`，进入 `Focusing`；
- `ReturnToOverview`：记录当前姿态，终点设为 `OverviewPose()`，进入 `Returning`；已经在全景或退回中时直接返回；
- `Update`：按时间推进，`smoothstep` 插值 target 和 distance，完成后切换到 `Focused` 或 `Overview`；
- `SetViewport`：全景时立即重新适配；退回过程中更新终点；推近/已聚焦时只更新投影宽高比，不改变焦点；
- `SetBounds`：开始时设置地图包围盒。

因为俯仰角和偏航角固定，`View()` 只需要 `lookAt(Position(), target, worldUp)`，不需要旋转插值。

## 测试

[`tests/camera_picking_test.cpp`](../tests/camera_picking_test.cpp) 不创建窗口，验证了：

- 16×8 地图的最小/最大角和格子中心；
- 屏幕中心射线在全景时命中地图中心；
- 聚焦完成后屏幕中心对准目标格；
- 退回后重新对准地图中心；
- 推近中途取消能进入 `Returning` 并正常结束；
- 地图最大边界属于地图外。

运行方式：

```powershell
cmake --build --preset windows-ninja-debug
.\build\windows-ninja-debug\camera_picking_test.exe
```

或者用 CTest：

```powershell
ctest --test-dir build/windows-ninja-debug --output-on-failure
```

## 验收

- [ ] 鼠标在网格上移动时，高亮格跟随鼠标，移出地图后消失；
- [ ] 全景左键点击格子，相机在约 0.35 秒内推近到该格；
- [ ] 聚焦后左键、右键或 `Esc` 都能退回；
- [ ] 推近中途按右键或 `Esc`，退回从当前位置开始，没有跳变；
- [ ] 连续执行“聚焦 → 退回”多次，全景取景不发生漂移；
- [ ] 退回过程中缩放窗口，最终全景仍然完整显示地图；
- [ ] `camera_picking_test` 通过；
- [ ] 程序运行 3 秒无崩溃，终端打印 OpenGL 和显卡信息。

## 可调整的旋钮

| 位置 | 参数 | 效果 |
|---|---|---|
| [`src/Camera.cpp`](../src/Camera.cpp) | `kFocusDistance = 6.0F` | 推近后相机到目标格的距离。越小越近，视野越窄。 |
| 同上 | `kTransitionSeconds = 0.35F` | 过渡时长。太短显得生硬，太长连续操作会拖沓。 |
| 同上 | `kScreenFill = 0.9F` | 全景占屏比例。 |
| 同上 | `kPitchDegrees = 60.0F` | 俯视角。 |
| [`src/main.cpp`](../src/main.cpp) 第 174 行 | `0.35F` | 高亮透明度。 |
| 第 177 行 | `0.02F` | 高亮离地高度，用来避免 z-fighting。 |
| [`src/Primitives.cpp`](../src/Primitives.cpp) | 高亮颜色 | 当前是琥珀色 `(0.98, 0.82, 0.32)`。 |

## 自检问题

1. 为什么不能直接用鼠标的窗口坐标去和世界空间求交？中间需要哪几步换算？
2. 高 DPI 屏幕上，`glfwGetCursorPos` 和 `glfwGetFramebufferSize` 的单位有什么不同？如果漏掉缩放会发生什么？
3. NDC 的 Y 轴和 GLFW 的 Y 轴方向相反，代码里在哪里做了翻转？
4. 为什么拾取必须使用当前帧的相机矩阵，而不是目标姿态的矩阵？
5. `ReturnToOverview` 为什么要把当前姿态记成起点？如果直接记全景姿态会怎样？
6. 高亮四边形为什么要抬高 0.02？如果不抬高，会出现什么现象？
7. 接入高度图后，哪些函数需要替换？`main.cpp` 的输入和渲染逻辑需要改吗？
8. 为什么屏幕中心的射线适合做相机状态的自动化测试？

## 下一步

- 高度图地形：替换 `IntersectGroundPlane` 为与地形求交，焦点 Y 取命中点高度；
- 塔的放置规则：路径周边可建造格、资源检查、放置后自动退回全景；
- 波次、敌人和塔的战斗闭环。
