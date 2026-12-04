# 第 5 步：防御塔拖动放置与部署费用

## 这一步要看到什么

- 窗口底部出现一行中文卡栏，左侧显示部署费用和回复进度；
- 三张塔卡分别对应单体塔、溅射塔、减速塔，显示费用和颜色；
- 按住一张卡拖到地图上时，鼠标所在格显示绿色或红色高亮，并出现半透明幽灵塔；
- 整个放置过程相机保持全景不动；
- 在合法格松开左键：扣除费用、生成方块塔；
- 在地图外、非法格或按右键 / `Esc` 松开：取消，不扣费、不生成塔；
- 费用不足的卡片置灰，显示“费用不足”。

## 操作

| 输入 | 效果 |
|---|---|
| 在塔卡上按住左键 | 进入拖动状态，选中该塔；相机不动 |
| 拖动到合法格 | 绿色高亮 + 绿色幽灵塔 |
| 拖动到非法格 / 已占用格 / 费用不足 | 红色高亮 + 红色幽灵塔 |
| 在合法格松开左键 | 放置成功，扣费 |
| 右键 / `Esc` | 取消拖动，不扣费 |
| 在底部 UI 上松开 | 取消，不会误放 |

## 新概念

### 1. DP 累加器

DP 不能写成“每帧 +1”，否则回费速度会随帧率变化。正确做法是累计时间：

```text
timer += dt
while (timer >= interval && dp < cap):
    timer -= interval
    dp += 1
```

- `TowerSystem::Update(dt)` 负责推进；
- DP 是整数，UI 的进度条用 `timer / interval`；
- 到达上限后停止累计，避免“满费后偷偷攒进度”。

### 2. 场景视口与底部 HUD

底部栏不是世界空间里的物体，而是屏幕 HUD。为了不挡住地图，场景只使用上方区域：

```text
窗口逻辑高度 H = 720
底部栏逻辑高度 B = 120
场景逻辑高度 = H - B = 600
```

需要同时处理三件事：

- **渲染**：`glViewport(0, barHeightPixels, fbWidth, sceneFbHeight)`；
- **相机投影**：`camera.SetViewport(fbWidth, sceneFbHeight)`，宽高比用场景区域；
- **鼠标拾取**：只把 `y < sceneHeight` 的鼠标位置当作场景输入，NDC 换算用场景宽高。

高 DPI 下，底部栏的逻辑高度要乘 `framebufferHeight / windowHeight` 才能得到帧缓冲像素高度。拾取使用逻辑坐标即可，因为宽高比的缩放会在 NDC 换算中抵消。

### 3. ImGui 与底部卡栏

ImGui 是立即模式 UI：每帧重新描述界面，后端负责生成绘制数据。

初始化顺序：

1. `ImGui::CreateContext()`；
2. 加载中文字体；
3. 设置样式；
4. `ImGui_ImplGlfw_InitForOpenGL(window, true)`；
5. `ImGui_ImplOpenGL3_Init("#version 450")`。

每帧：

1. `ImGui_ImplOpenGL3_NewFrame()` + `ImGui_ImplGlfw_NewFrame()` + `ImGui::NewFrame()`；
2. 调用 `GameUi::Draw(...)` 生成 UI 并读取卡片点击；
3. 更新游戏和渲染场景；
4. `ImGui::Render()`，恢复到全窗口视口后调用 `ImGui_ImplOpenGL3_RenderDrawData`。

卡片没有用 `ImGui::Button`，而是用绘制列表手动画矩形和文字，再用 `IsMouseHoveringRect` + `IsMouseClicked` 检测按下。原因是按住按钮时 ImGui 会持续捕获鼠标，可能让场景拖动拿不到鼠标状态；手动画卡片可以避免这个冲突。

### 4. 中文字体

ImGui 默认字体只有 ASCII。`GameUi::LoadChineseFont()` 会依次尝试：

```text
C:/Windows/Fonts/msyh.ttc
C:/Windows/Fonts/msyhbd.ttc
C:/Windows/Fonts/simhei.ttf
C:/Windows/Fonts/simsun.ttc
```

使用 `GetGlyphRangesChineseSimplifiedCommon()` 限制字符集大小。字体文件只在运行时读取，不提交到仓库；找不到时退回默认字体并打印警告。

`io.IniFilename = nullptr` 用来阻止 ImGui 在当前工作目录生成 `imgui.ini`。

### 5. 拖动状态机

```text
Idle（全景）
 │ 在卡片上按下左键
 ▼
Dragging（仍然全景，相机不动）
 │ 移动鼠标：更新悬停格、幽灵塔、绿/红高亮
 │
 ├── 松开左键 + 合法格 ──> 扣费、生成塔
 │
 └── 松开左键 + 非法/地图外/右键/Esc ──> 取消
 │
 ▼
Idle（仍是原来的全景）
```

- 放置流程不调用 `Camera::FocusOn` / `ReturnToOverview` / `MoveFocusTarget`；
- `Camera` 里的聚焦能力保留，供以后查看塔详情或升级/出售界面使用；
- 拖动状态只保存在主循环，渲染和拾取每帧使用当前全景矩阵。

### 6. 纯逻辑与渲染分离

`TowerSystem` 不包含任何 OpenGL 调用：

- DP、回复、费用、占格、放置、升级、出售都在这里；
- 用 `std::vector<std::optional<TowerInstance>>` 按 `z * cellsX + x` 存塔；
- 可以无窗口运行 `tower_system_test`；
- 渲染层只读取 `Towers()` 和 `Definition()`，不修改逻辑状态。

### 7. `uTint` 与透明

`mesh.frag` 现在输出：

```glsl
FragColor = vec4(vColor * uTint, uAlpha);
```

- 网格：`uTint = (1,1,1)`，`uAlpha = 1`；
- 已建塔：`uTint = 塔的颜色`，`uAlpha = 1`；
- 幽灵塔：`uTint = 绿色/红色`，`uAlpha = 0.45`；
- 格子高亮：白色顶点色 × 绿/红 `uTint`，`uAlpha = 0.35`，抬高 0.02 避免 z-fighting。

## 代码结构

| 文件 | 职责 |
|---|---|
| [`src/TowerSystem.h`](../src/TowerSystem.h) / [`src/TowerSystem.cpp`](../src/TowerSystem.cpp) | 塔定义、DP、回复、占格、放置、升级、出售 |
| [`src/GameUi.h`](../src/GameUi.h) / [`src/GameUi.cpp`](../src/GameUi.cpp) | ImGui 底部栏、中文字体、卡片命中检测 |
| [`src/TowerRenderer.h`](../src/TowerRenderer.h) / [`src/TowerRenderer.cpp`](../src/TowerRenderer.cpp) | 单位立方体、已建塔、幽灵塔 |
| [`src/main.cpp`](../src/main.cpp) | 场景视口、拖动状态、输入路由 |
| [`src/Primitives.cpp`](../src/Primitives.cpp) | 单位立方体、白色高亮面 |
| [`assets/shaders/mesh.frag`](../assets/shaders/mesh.frag) | `uTint` 和 `uAlpha` |
| [`tests/tower_system_test.cpp`](../tests/tower_system_test.cpp) | DP、放置、上限、费用不足、返还测试 |

## main.cpp 分块讲解

### 1. 常量（第 36–44 行）

| 行 | 内容 | 作用 |
|---|---|---|
| 38–40 | 地图 16×8、1 格 1 单位 | 和上一步一致 |
| 42–44 | 高亮颜色、无色调 | 绿色/红色高亮和普通绘制 |

### 2. 资源与 ImGui 初始化（第 95–125 行）

| 行 | 内容 | 作用 |
|---|---|---|
| 95–106 | `MapGrid`、`Camera`、`TowerSystem`、`Shader`、网格、高亮、`TowerRenderer` | 场景和塔的资源 |
| 111–115 | ImGui context、中文字体、样式 | UI 基础设施 |
| 117–125 | GLFW / OpenGL3 后端 | 后端初始化失败时抛异常，由 `catch` 清理 |

### 3. 场景视口与更新（第 145–161 行）

| 行 | 内容 | 作用 |
|---|---|---|
| 146–154 | 计算底部栏的帧缓冲高度 | 高 DPI 缩放 |
| 155–158 | 场景帧缓冲高度、逻辑高度 | 渲染和拾取共用 |
| 160–161 | `SetViewport`、`TowerSystem::Update` | 全景宽高比和 DP 推进 |

### 4. UI 与拖动开始（第 163–172 行）

| 行 | 内容 | 作用 |
|---|---|---|
| 163–167 | ImGui 新帧 + `GameUi::Draw` | 得到按下的卡片 |
| 169–172 | 卡片按下 | 开始拖动，相机保持不动 |

### 5. 拾取（第 174–194 行）

| 行 | 内容 | 作用 |
|---|---|---|
| 178–182 | `cursorInScene` | 只接受场景区域内的鼠标 |
| 184–194 | 构造射线、与 y=0 求交、转格子 | 得到悬停格 |

### 6. 取消与放置（第 196–219 行）

| 行 | 内容 | 作用 |
|---|---|---|
| 196–206 | 右键 / Esc | 清除拖动 |
| 208–209 | 读取左键 | 松开时结算 |
| 212–219 | 松开左键 | 合法则 `Place`、扣费；否则取消 |

### 7. 绘制（第 221–270 行）

| 行 | 内容 | 作用 |
|---|---|---|
| 224 | 清屏 | 全窗口清一次 |
| 226–229 | 设置场景视口 | 只画上方区域 |
| 231–237 | 网格 | `uTint = 白`，`uAlpha = 1` |
| 239 | 已建塔 | 每个塔设置颜色和模型矩阵 |
| 241–265 | 拖动高亮 + 幽灵塔 | 开启混合，绿/红 tint |
| 267–270 | 恢复全窗口视口，渲染 ImGui | 底部栏覆盖下方区域 |

## TowerSystem 的逻辑

- `Definition(type)`：返回费用、升级费用、颜色、尺寸和中文名；
- `Update(dt)`：DP 累加器；
- `CheckPlacement`：按“边界 → 可建造 → 占用 → 费用”的顺序返回失败原因；
- `Place`：成功后扣费、写入塔实例、返回 id；
- `Upgrade`：等级 < 2 且费用足够时扣费、升级、累加投入；
- `SellRefund`：`floor(investedDp * 0.7)`；
- `Sell`：返还并清空格子，DP 不会超过上限。

第一版 `m_buildable` 全部为 true，等路径系统接入后再设置真实掩码。

## 测试

```powershell
.\build\windows-ninja-debug\tower_system_test.exe
.\build\windows-ninja-debug\camera_picking_test.exe
```

或者：

```powershell
ctest --test-dir build/windows-ninja-debug --output-on-failure
```

`tower_system_test` 覆盖：

- 初始 DP、回复间隔、上限、满费进度；
- 放置扣费、占格、地图外、费用不足；
- 升级费用、2 级上限；
- 出售返还 `floor(总投入 × 0.7)`、出售后格子清空、满费不溢出。

## 可调整的旋钮

| 位置 | 参数 | 效果 |
|---|---|---|
| [`src/TowerSystem.h`](../src/TowerSystem.h) | `kInitialDp` / `kDpIntervalSeconds` / `kDpCap` | 初始费、回复间隔、上限 |
| [`src/TowerSystem.cpp`](../src/TowerSystem.cpp) | `kDefinitions` | 三种塔的费用、升级费用、颜色、尺寸 |
| 同上 | `kSellRefundRate` | 出售返还比例，默认 0.7 |
| [`src/main.cpp`](../src/main.cpp) | 放置流程 | 相机保持全景，不调用聚焦/回正 |
| [`src/GameUi.h`](../src/GameUi.h) | `kBottomBarHeight` | 底部栏高度 |
| [`src/Camera.cpp`](../src/Camera.cpp) | `kFocusDistance` | 推近距离 |
| [`src/TowerRenderer.cpp`](../src/TowerRenderer.cpp) | 幽灵塔颜色、透明度 | 绿色/红色反馈 |
| [`src/main.cpp`](../src/main.cpp) 第 299 行 | 高亮透明度 0.35 | 格子高亮强度 |

## 验收

- [x] 底部栏中文显示正常；
- [x] DP 每 1.5 秒 +1，进度条更新；
- [x] 买不起的卡置灰，显示“费用不足”；
- [x] 拖动卡片显示幽灵塔和绿/红高亮；
- [x] 拖动和放置全程相机保持全景不动；
- [x] 松开左键放置、扣费；
- [x] 右键 / Esc 取消；
- [x] 两个测试可执行文件通过；
- [x] 实际拖动流程通过截图验证；
- [ ] 不同窗口宽高比下的手工回归（建议做一次）。

## 自检问题

1. 为什么 DP 回复必须用 `dt` 累加，而不能每帧 +1？
2. 场景视口和窗口视口分别用在哪三处？如果只改 `glViewport` 而不改拾取，会发生什么？
3. 为什么 `TowerSystem` 不包含任何 OpenGL 调用？
4. 为什么放置塔时保持全景不动？如果拖动时推近，会带来哪些落点判断问题？
5. `Camera` 的聚焦能力目前没有用于放置，保留它有什么用途？
6. `uTint` 如何同时支持三种塔的颜色和绿/红幽灵塔？`uAlpha` 在哪一步开启混合？
7. 新增第四种塔需要改哪些地方？（枚举、定义表、UI 循环、颜色/尺寸）
8. 地形高度接入后，拾取、焦点高度和塔的摆放高度分别要改哪里？
9. 升级 / 出售 UI 如果启用了相机聚焦，应该复用哪一个状态和哪一条输入流程？

## 下一步

T2：点击已建塔进入详情，补升级和出售 UI；之后接路径、敌人、攻击和波次。
