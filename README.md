# 3D Tower Defense

四人小组的计算机图形学期末项目：基于 **C++17** 与 **纯 OpenGL 4.5 Core（零非核心扩展）** 制作的 3D 塔防游戏与现代实时渲染引擎。玩法受《明日方舟》启发，包含「经典试验场」与「灰蕈旧水坝」两张完整可玩的 16×8 立体关卡，并内置中文化双模式 `F1` 渲染调试与性能分析台。

项目协作约定与已定稿架构基线见 [AGENTS.md](AGENTS.md)。

## 快速体验与常用快捷键

直接双击根目录 `run.bat`（或运行 `.\build\windows-ninja-release\tower_defense.exe`）启动，默认以 **高画质性能 (High)** 与 **关卡 1：经典试验场** 开局，并自动唤醒 Windows 独显（无独显设备自动回退核显）。

| 按键 / 操作 | 功能说明 |
|---|---|
| **F1** | 打开/关闭中文渲染调试台（默认一屏极简演示模式 + 统一互斥调试视图，可展开 4 标签专家模式与导出 ASCII CSV） |
| **F2** | 切换关卡：**关卡 1：经典试验场** ↔ **关卡 2：灰蕈旧水坝**（三层大落差 + 配对传送门 + 蘑菇生态） |
| **F9** | 开启/关闭 Catmull-Rom 电影镜头巡游（支持在 `F1` 勾选「暂停时继续巡游」拍子弹时间） |
| **F8** | 节拍动作彩蛋（《朋友的酒》DJ 版，塔、怪物与蘑菇随节拍垂直压扁/弹跳，脚底贴地且阴影同步律动） |
| **1 / 2 / 3 / 4 / 5 / 6 / 0** | 手动切换环境：常态 / 涨潮 / 落潮 / 黑暗 / 低温 / 源石风暴 / 恢复自动时间轴 |
| **空格 / Enter / T / R** | 开波或暂停及继续 / 开波 / 切换 1× 与 2× 倍速 / 重开当前关卡 |
| **V / L** | 显隐敌人流向箭头与风暴 3D 风场 / 切换演示减重（用于测试推拉与重量） |
| **左键 / 右键拖动 / 滚轮 / WASD / F** | 选卡与四方向部署、点选聚焦塔与侦察 / 旋转相机 / 缩放 / 平移 / 回到全景 |
| **X / Delete / Esc** | 撤退选中塔、箱子或清除落石 / 取消部署或关闭详情（空闲时退出） |

## 现代实时渲染架构（纯 OpenGL 4.5 Core）

渲染管线按四大子系统组织，全部使用 DSA 离屏渲染与四帧异步时间戳 `GpuTimer`（支持 `F1` 面板一键切换 **传统基线 / 高画质 / 极致** 预设与统一互斥调试透视视图）：

### 1. 几何、资产与 GPU 驱动裁剪
- **GPU-Driven MDI**：静态 `.glb` 资产合并至单一 Mega-Buffer，4 张 `256×256`（9 级 Mip）`GL_TEXTURE_2D_ARRAY` 与 64 字节 `std430` `MaterialSSBO` 驱动单条 `glMultiDrawElementsIndirect` 绘制（零扩展，使用 `glVertexArrayBindingDivisor = 1` 传递可见实例索引）。
- **Two-Pass Hi-Z 遮挡剔除**：每帧 Compute 构建 `GL_RG32F`（`R=Min, G=Max`）保守深度金字塔，6 平面视锥 + Hi-Z 两级遮挡剔除杜绝快速转镜 1 帧闪烁，统计计数采用 3 槽零超时栅栏异步回读。
- **精细地形与表面细节**：4 通道自然哑光 Height-Lerp PBR 地形、切线空间 POM 视差遮蔽与凹槽自阴影、零深度反馈环 G-Buffer 延迟贴花（共鸣能量裂纹、冰霜冻痕与战斗焦痕）。

### 2. 光照、阴影、次表面散射与世界空间全局光照
- **方向光与聚光灯阴影**：4 级包围球 + 纹素对齐稳定化 CSM、方向光正交 PCSS（配合 `dFdx`/`dFdy` 接收面深度偏移）、屏幕空间接触阴影（Contact Shadows），以及 `2048×2048` 4×4 `Spot Shadow Atlas`（为黑暗模式塔灯提供地表阴影与体积光立体黑影柱）。
- **多光源、面光源与 Jimenez SSSS**：Cook-Torrance PBR + 动态重烤 Split-Sum IBL、`16×16` Compute 屏幕瓦片光源裁剪（含热力图）、Heitz (2016) `64×64` LTC 实时矩形面光源，以及 **Jimenez (2015) 可分离屏幕空间次表面散射（SSSS）**（利用 `RT3.a` 有符号编码零新增 RT 且不触碰 `RT3.b` 的 TAA 历史深度，在延迟光照阶段拆离 Diffuse/Specular 仅对 Diffuse 做双趟 13-tap 深度感知能量守恒卷积，为大橙色零自发光巨菇与蒙皮怪物呈现肉质暖橙透光同时保住锐利湿润高光）。
- **世界空间全局光照（VXGI）与反射**：针对 16×4×8 沙盘定制的 `128×32×64` 辐射体素 + **Crassin (2011) 6 方向各向异性 Mipmap + 近场 Mip 0 遮挡修正**（离屏不熄灭，薄墙隔光对比度大幅提升，保留 SSGI 与各向同性实时对照）；Hi-Z 层次加速 SSR（5 级 Mip 粗糙度模糊 + 五次连续置信度平滑回退 IBL）。

### 3. 物理水体、大气、体积雾与实时传送门
- **物理浅水流体与潮汐干湿**：`256×128` 虚拟管道法浅水方程（Virtual Pipe SWE，6 子步 Compute 模拟，支持高台双泄洪瀑布、深坑持续排水、石柱绕流、风场切应力与怪物/石柱交互涟漪）+ OpenGL 4.5 硬件曲面细分（TCS/TES 动态 LOD 零裂缝）+ 视角增强对称波纹折射与焦散 + 退潮动态湿润度衰减图（湿润石板自动触发 SSR 反光后缓慢晒干）。
- **大气、云海与 3D 体积雾**：Hillaire (2020) 三张物理大气 LUT（Transmittance / Multi-Scattering / Sky-View）实时联动太阳色温与动态 IBL；Perlin-Worley 3D 体积云（`4×4` Bayer 时域分帧）+ `256×256` 沙盘/Froxel/VXGI 动态云影；`160×90×64` Froxel 3D 时域体积雾统一太阳丁达尔、塔灯阴影光柱与风暴沙尘。
- **真·门中门实时透视传送门**：为配对传送门渲染 `512×512` `GL_RGBA16F` 离屏虚拟相机视图，结合 **Lengyel (2007) 斜近平面投影**裁除出口背后实心坝体，同时联动 LTC 面光源、VXGI 辐射、ReactiveMask 与跨层瞬移速度重置。

### 4. 时域抗锯齿、电影后处理与战斗 VFX
- **时域与电影后处理链**：Halton (2, 3) 亚像素抖动 + 蒙皮 `prevJoints` 运动矢量缓冲 + 反应遮罩（Reactive Mask）与深度揭露剔除的 YCoCg 方差裁剪 TAA；McGuire (2012) Tile-Max/Neighbor-Max 动态模糊；点塔联动 HDR 散景景深（DoF）；Jimenez Karis/Tent 多级物理 Bloom；Compute 256-bin 自动曝光直方图；五环境程序化 3D LUT 电影调色与 FXAA。
- **GPU 战斗 VFX 与 WBOIT**：只读观测战斗快照触发的 Compute 爆发粒子 + 实例化等离子弹道、扇形冲击波、空气炮环、电磁锁链、冰晶碎片与石柱扬尘（含软粒子深度柔化）；McGuire (2013) WBOIT 顺序无关半透明承载折射次表面冰壳与荧光果冻小蘑菇。

## RTX 5060 2.5K 实测性能概览

测试环境：NVIDIA GeForce RTX 5060 Laptop GPU，Windows 11，Release 构建，窗口 `2560×1494`，`High Auto` 内部渲染 `1309×764`，`Ultra Fixed` 锁定原生 `2560×1494`。

| 测试场景 | 预设口径 | Total GPU (ms) | 整帧 (ms) | 典型表现 |
|---|---|---:|---:|---|
| 低温多冰壳交战（固定 1/60s 基准） | High Auto (`1309×764`) | 4.45 / 5.88 / 6.19 *(P50/95/99)* | 5.57 *(P50)* | ~180 FPS |
| 低温多冰壳交战（固定 1/60s 基准） | Ultra Fixed (`2560×1494`) | 13.50 / 15.45 / 16.19 *(P50/95/99)* | 14.30 *(P50)* | ~70 FPS |
| 黑暗多塔聚光灯（固定 1/60s 基准） | High Auto (`1309×764`) | 3.73 / 5.02 / 5.22 *(P50/95/99)* | 5.08 *(P50)* | ~197 FPS |
| 黑暗多塔聚光灯（固定 1/60s 基准） | Ultra Fixed (`2560×1494`) | 9.39 / 10.49 / 11.25 *(P50/95/99)* | 10.07 *(P50)* | ~99 FPS |
| 潮汐低机位巡游（固定 1/60s 基准） | High Auto (`1309×764`) | 4.50 / 6.05 / 6.62 *(P50/95/99)* | 6.11 *(P50)* | ~164 FPS |
| 潮汐低机位巡游（固定 1/60s 基准） | Ultra Fixed (`2560×1494`) | 14.75 / 17.23 / 17.73 *(P50/95/99)* | 15.24 *(P50)* | ~66 FPS |
| 灰蕈旧水坝（4 扇 512² 传送门 + SSSS） | High Auto (`1309×764`) | 6.29（中位，含 `SsssPass 0.093 ms`） | 7.88 | **127.0 FPS** |
| 灰蕈旧水坝（4 扇 512² 传送门 + SSSS） | Ultra Fixed (`2560×1494`) | 12.82（中位，含 `SsssPass 0.313 ms`） | 14.06 | **71.1 FPS** |

关键专项消融结论：
- **Froxel 3D 体积雾 vs 屏幕空间体积光（2.5K 原生 Ultra）**：`4.609 ms → 0.279 ms`（提速 **16.5×**）。
- **GPU-Driven MDI vs CPU 逐物体提交（2,048 带贴图外围实例 / 6,160 子网格）**：2.5K `High` 由 `53.9 FPS` 升至 `179.2 FPS`（**3.32×**），Draw Calls 从 `6,160` 压至 `1`。
- **各向异性 6 方向 VXGI vs 各向同性 VXGI（薄墙 1,681 采样点）**：正面溢色增强 **+63.5%**，墙背漏光压低 **-56.6%**，新增显存仅 `1.714 MiB`。
- **Jimenez (2015) 可分离 SSSS（灰蕈旧水坝 2.5K）**：`High` 仅增加 `0.093 ms`、`Ultra` 原生 2.5K 仅增加 `0.313 ms`，大蘑菇 `RT2 Emissive` 保持纯黑 `(0,0,0)` 且零外轮廓渗色。

## 核心玩法与双关卡机制

- **四方向部署与经济循环**：开局 10 费（上限 99，开波每秒回 1 费）；支持直线塔、高台扇形塔、推击手、牵引手、冰霜塔、阻路箱（配额制 + 防堵校验）与浮板（涨潮解锁，退潮后路格留存、深坑阵亡）。撤退返还半费（向下取整）并触发同塔型 10 秒再部署冷却。
- **阻挡、推拉位移与重量系统**：地面塔按阻挡上限拦截同格敌人并承受反击；推击手/牵引手结合敌人基础与有效重量（`L` 键可演示减重）实现平滑跨格位移与落坑秒杀（金点表示落坑免疫）。
- **功能地板与动态环境**：源石（扣血加攻）、治疗、加速、深坑、可击倒石柱（倒下扫两格并产生可撤除落石）、微荧光共鸣蔓延地板（压制积攒异常条→眩晕释放敌人→涨潮可冲刷）；自动/手动五环境（常态、潮汐、黑暗照明扇区、低温部署冻结、源石风暴风场）。
- **双关卡与跨高度传送门**：
  - **关卡 1：经典试验场**：16×8 标准高低台与支路地图，用于全面验证全部基础与环境机制；
  - **关卡 2：灰蕈旧水坝（`F2` 切换）**：三层立体大落差（上游高坝 `Y=+1.60` 双泄洪瀑布 → 中游发光蘑菇河谷 `Y=0.00` + 薄坝隔墙 + 双排水深井 → 东岸高台 `Y=+0.90`），通过 2 对配对传送门实现跨高度流场寻路与实景透视。

## 程序化 3D 资产管线

项目所有模型均采用 **glTF 2.0 + `cgltf`** 运行时加载（零 Assimp 依赖，零无许可外部素材），由脚本可复现生成并由 `CMakeLists.txt` 自动同步至运行目录 `assets/models/`：

- **蒙皮动画怪物**（Blender 4.5 LTS 无界面生成，`Walk / Attack / Idle` 骨骼动画）：
  - `assets/models/monster.glb`（红色角怪，312 顶点、8 骨骼）— `tools/blender/make_monster.py`
  - `assets/models/furmonster.glb`（黄色长毛怪，1,876 顶点、9 骨骼）— `tools/blender/make_furmonster.py`
- **静态硬表面 PBR 资产与蘑菇生态**（支持 Blender 4.5 无界面与纯 Python 标准库零依赖双模式导出，严格接地 `|minY| < 1e-3`、内嵌统一 `256×256` 四通道 PBR PNG）：
  - 4 种塔（`tower_linear / fan / pusher / puller.glb`）+ 4 种交互物件（`route_box / pillar / rubble / float_pad.glb`）— `tools/blender/make_static_assets.py`
  - 3 类蘑菇生态（`mushroom_glass / mushroom_jelly / mushroom_cluster.glb`）— `tools/blender/make_fungi_assets.py`

重新生成全部静态与蘑菇资产：

```powershell
python tools/blender/make_static_assets.py -- assets/models
python tools/blender/make_fungi_assets.py -- assets/models
```

## 构建、测试与工具链

仓库使用 **CMake 3.25+、Ninja、MSVC（VS 2022/2026）与 vcpkg manifest 模式**（`x64-windows` triplet），依赖包括 GLFW、GLAD 4.5、GLM、Dear ImGui（GLFW + OpenGL3 后端）、`cgltf` 与 `stb_image`。

### 双击运行（Windows）

- 双击 `run.bat`：Debug 构建并启动；
- `run.bat --release`：Release 构建并启动；
- `run.bat --build-only`：仅构建不启动。

### 手动命令行构建与无窗口测试

在 **x64 Developer PowerShell for Visual Studio** 中进入项目根目录（请确保 `VCPKG_ROOT` 指向完整的纯英文路径 vcpkg 检出，而非 VS 自带精简版）：

```powershell
$env:VCPKG_ROOT = "$env:USERPROFILE\vcpkg"
chcp 65001
cmake --preset windows-ninja-release
cmake --build --preset windows-ninja-release
ctest --test-dir build/windows-ninja-release --output-on-failure
.\build\windows-ninja-release\tower_defense.exe
```

10 个无窗口 CTest（`camera_picking_test`、`game_test`、`deployment_test`、`environment_test`、`economy_test`、`route_test`、`terrain_test`、`displacement_test`、`blocking_test`、`model_test`）均严格独立于 GLFW / OpenGL / ImGui，覆盖全部核心逻辑、跨高度传送门寻路以及全部 2 个蒙皮与 11 个静态 `.glb` 贴图/切线校验。

## 提交与分支规则

所有改动均走 **英文短分支 → Pull Request → `main`**，不直接向 `main` 提交，不对共享分支 `git push --force`：

```powershell
git switch main
git pull --ff-only
git switch -c feature/your-topic
# 改动、编译并确认 /W4 零警告、10/10 CTest 全绿
cmake --build --preset windows-ninja-debug
ctest --test-dir build/windows-ninja-debug --output-on-failure
git add <明确的文件>
git commit -m "模块：说明改了什么与为什么"
git push -u origin feature/your-topic
```

- 禁止提交：`build/`、`out/`、`vcpkg_installed/`、`.tools/`、`CMakeUserPresets.json`、`imgui.ini`、`*.blend1`、个人绝对路径与无许可素材。
- PR 合并后删除远端与本地功能分支，并切回 `main` 快进。
