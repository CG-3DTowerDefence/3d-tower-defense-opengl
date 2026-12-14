# 3D Tower Defense · 工程基线与协作契约

> 当前基线：**Phase 2D-2 封版**（已合入 Phase 1 F3、Phase 2A 水体、Phase 2B 朝向格阵、Phase 2C 部署虚影/中文 HUD、Phase 2D-1 八职业塔侧全量 VFX 与 31 条 NLA 轨道、Phase 2D-2 敌人程序化特效/异常状态视觉与破障石正式表现），C++17 + 纯 OpenGL 4.5 Core，Debug / Release 双配置 `/W4` 0 警告、**30/30 CTest** 全绿。

## 1. 精确构建、测试与依赖抽检命令（Windows x64）

```powershell
# 1) 双配置编译（先 chcp 65001 + vcvars64.bat；Ninja 需完整访问 vcpkg，不可用 MinGW cmake 驱动）
cmd /c 'chcp 65001 >nul && call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul && D:\mingw64\bin\ninja.exe -C build/windows-ninja-debug'
cmd /c 'chcp 65001 >nul && call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul && D:\mingw64\bin\ninja.exe -C build/windows-ninja-release'

# 2) 全量 30/30 CTest（必须设置 TEMP/TMP 指向仓库 build/tmptest，防止 route_test 异常退出）
New-Item -ItemType Directory -Force build\tmptest | Out-Null
$env:TEMP = $env:TMP = (Resolve-Path build\tmptest).Path
D:\mingw64\bin\ctest.exe --test-dir build/windows-ninja-debug --output-on-failure
D:\mingw64\bin\ctest.exe --test-dir build/windows-ninja-release --output-on-failure

# 3) 公共头依赖有效性抽检（若 MSVC /showIncludes 乱码则按 UTF-8 重新生成干净配置）
D:\mingw64\bin\ninja.exe -C build/windows-ninja-debug -t deps CMakeFiles/tower_defense.dir/src/SceneRenderer.cpp.obj
```

- Release 离线配置补充参数：`-DVCPKG_MANIFEST_INSTALL=OFF -DVCPKG_INSTALLED_DIR=<repo>/build/windows-ninja-debug/vcpkg_installed`。
- 实窗截图须先调用 `SetProcessDPIAware()`；键鼠注入用 `AttachThreadInput + SetForegroundWindow`；正式程序须向 `GLFW30` 窗口发 `WM_CLOSE` 正常退出后再读取 Debug `TOTAL_GL_ERRORS`。

## 2. 硬性红线（不可逾越）

- **零 Git 写操作**：严禁执行 `git add / commit / push / tag / reset --hard`（所有 Git 写操作由用户本地统一执行）。
- **零断言放宽**：严禁删减或放宽任何现有 CTest / `CHECK` 断言；30 个无窗口 CTest 与 `editor_test_core` 严禁引入 GL / GLFW / ImGui 依赖。
- **零警告与内存契约**：Debug / Release 双配置 MSVC `/W4` 严格 **0 警告**；`sizeof(Game::Enemy) == 736 B`；战斗热路径与同关 `Reset()` 零动态堆分配（`combat_no_alloc_test` 全路径 `new=0 crt=0`）。
- **纯 OpenGL 4.5 Core**：禁止任何非核心扩展（如 `ARB_bindless_texture`、`EXT_texture_filter_anisotropic`、`glMultiDrawElementsIndirectCount`）。
- **实窗零误差验收**：RTX 5060 双档（`1280×720` MDI + `2560×1494` 常规，原生 `1.00`）正常 `WM_CLOSE` 退出 `TOTAL_GL_ERRORS = 0`，`Space` 暂停双帧归一化像素差严格 `MAX = 0 / MEAN = 0`。
- **工作区洁净**：一切临时脚本、截图、日志与中间产物仅允许写入 `build/`（或对话 scratch 目录），严禁污染仓库源码根目录。

## 3. 项目特有技术约定

- **主视图透明顺序**：严格保持 `Water → GroundHints → Portal → WBOIT → Weather → Froxel3D → TAA/Bloom/ACES`；Portal 写深度后按需刷新并共享深度快照。
- **统一坐标系与朝向**：8 职业塔、`drone_carlton_pbr.glb` 与幻影战马局部正面均为 `-Z`，世界朝向统一走 `ClassFacingToYaw()` / `ClassModelYawOffset()`；索敌与地砖高亮共用单一事实源 `td::TowerRange`。
- **水体与地形通道**：浅水 SWE 复用 `TerrainHeight.a`；围栏 `TileKind::Fence` 地面干员可部署、敌人不可达、空降禁用且不阻水；`TileKind::Void` 跳过地形/VXGI/贴花生成。
- **GPU 绑定与状态自清理**：新增 VFX/计算 SSBO 使用槽位 `9..14`，严禁占用 UBO `binding = 0`（`CloudShadowBounds`）；Compute 调度后按消费者补齐 `glMemoryBarrier`；所有渲染 Pass 出入口显式恢复触碰的 GL 状态；跨帧/地图相关缓冲全部接入 `IRenderModule` 生命周期总线（`OnResetHistory` / `OnLevelRebuilt` / `OnResize`）。
- **时间与只读观测契约**：所有动画、VFX、粒子、XPBD 飘带与 HUD 脉冲相位严格绑定 `Environment::AnimationTime()`（`Space` 暂停零漂移）；视觉事件使用定长 `std::array<td::CombatVisualEvent, 256>`，渲染与 HUD 仅只读消费 `Game` 状态（先锋 `+3` 费 HUD 脉冲直读 `VanguardCostPulseSeq/SimTime`，禁止猜测 `Cost()` 差值）；独立猫与幻影战马复用 `MotionSlotCache` 实现 TAA `prevModel` 连续/瞬移分流。
- **冻结子系统边界**：除明确授权外，不动无头战斗数值与 `TowerRange` 格阵、不动 Phase 2A 水体、不动 Phase 1 F3 编辑器、不动 `assets/levels/` 五张内置地图 JSON（关卡与自动备份上限均为 1 MiB）。

## 4. 协作与交付节奏

- **基于证据质疑**：若源码或实测结果与任务假设存在实质冲突，直接给出文件/行号/实测依据并说明影响。
- **推进与停顿边界**：清晰且可逆的实现任务直接落地并自检；仅当遇到不可逆的玩法规则变更或重大视觉分歧时停下确认。
- **分层验证**：开发期按改动模块运行增量相关测试；里程碑封版交付前必须完成 Debug/Release `/W4` 0 警告、双配置 `30/30` CTest、`ninja -t deps` 抽检、RTX 5060 双档实窗与 `git diff --check`，用简明中文汇报改动、验证数据与截图路径。
