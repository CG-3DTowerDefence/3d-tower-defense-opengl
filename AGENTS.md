# 项目背景

我们是四人小组，正在做计算机图形学期末项目：基于 C++17 和 OpenGL 4.5 的 3D 塔防游戏。玩法受《明日方舟》启发。

## 已确定的玩法方向与当前原型状态

- 8×16 地图（横向 16 列、纵深 8 行），高度图/立体格地形，1 格 = 1 世界单位；支持按 **F2** 或在 **F1** 面板切换 **关卡 1：经典试验场** 与 **关卡 2：灰蕈旧水坝（三层大落差 + 双泄洪瀑布 + 两对跨高度传送门）**。
- 敌人沿指定路格行进，从终点反推四邻接流场（普通行走严格限制高差 `<= 0.35`，配对传送门增加有向边 `exit -> entry`）；放置或回收箱子会实时更新路线并防堵死。
- 已完成 Phase 2–10 玩法闭环：5 种功能塔（直线/扇形/推击/牵引/冰霜）、阻路箱、浮板、可击倒石柱与落石、源石/治疗/加速/微荧光共鸣功能地板、阻挡与重量推拉、5 种动态环境（常态、潮汐、黑暗、低温、源石风暴）、3D 角标与受击反馈、F8 节拍律动彩蛋（含水坝全蘑菇同步弹跳与阴影律动）及双关卡两波试玩。
- 相机默认从全景视角开始，支持主动平移、缩放和拖拽旋转；点击已部署塔时聚焦，切塔直接平滑过渡，取消选中或撤退当前塔时回全景。部署确认和箱子操作不触发聚焦。
- 远期完整版玩法目标（待最终定稿）：3 类升级线（各 2 级升级）、3 种独立属性敌人、10 波关卡、卖塔返还比例统一。

## 技术栈与已完成渲染管线（Step 1–19）

- **核心技术栈**：C++17、纯 OpenGL 4.5 Core（不使用非核心扩展）、CMake + Ninja + vcpkg（`x64-windows`）、GLFW、GLAD、GLM、cgltf、stb_image、Dear ImGui。
- **默认启动画质与交互**：默认以 **高画质性能 (High)** 预设启动；按 **F1** 打开全中文渲染调试台，可在 **传统兼容 (Legacy)**、**高画质性能 (High)** 与 **极致画质 (Showcase Ultra)** 间一键实时切换；按 **F2** 切换「经典试验场」与「灰蕈旧水坝」；按 **F9** 开启/停止 23 秒闭环电影巡游（`CinematicCamera`，含两关独立巡游轨）。
- **现代延迟渲染管线（Step 1–19）**：
  - **基础与阴影（Step 1–4B）**：离屏 HDR (`RGBA16F`) + ACES Filmic、4 级 CSM + PCSS 软阴影（可切单级 2A）、金属-粗糙度 PBR + IBL 环境光、4 目标 G-Buffer (`RT0–RT3`) 与 16×16 Compute Tiled Deferred 光照剔除（支持 Step 17 独立回放瓦片直方图诊断）。
  - **屏幕空间与水体/粒子（Step 5–9A）**：物理多级 HDR Bloom、半分辨率双边滤波 SSAO、GPU Compute 天气软粒子、SSR 屏幕空间反射、SWE Compute 浅水波模拟与曲面细分水体、16 槽位聚光灯阴影图集、点塔自动聚焦散景景深 (DoF)、半分辨率 SSGI 全局光照与地形 POM 视差遮蔽贴图。
  - **时域与电影级后处理（Step 9B–10B）**：16 帧 Halton(2,3) 亚像素抖动隔离、`RT3` 运动矢量缓冲（含蒙皮 `prevJoints` 骨骼速度）+ TAA Resolve、McGuire (2012) 三步动态模糊、Compute 256-bin 自动曝光、5 环境程序化 3D LUT 调色与暗角、屏幕空间接触阴影与零反馈环 G-Buffer 延迟贴花。
  - **物理大气、体积雾与 GPU-Driven（Step 11A–12B）**：Hillaire (2020) 三 LUT 实时物理大气散射 + 动态 IBL 联动、`160×90×64` Froxel 3D 视锥体素体积雾（保留 7B 屏幕空间光束对照）、纯 OpenGL 4.5 Core GPU-Driven 管线（合并 Mega-Buffer + Compute 6 平面视锥剔除 + `glMultiDrawElementsIndirect` + 64 字节 `std430` `MaterialSSBO` + 4 张 9 级 Mipmap 的 `256×256` `GL_TEXTURE_2D_ARRAY`）。
  - **自然湿润地形与 Hi-Z 深度金字塔（Step 13A–13B）**：4 层 `256×256` 程序化 PBR 纹理阵列（`TerrainMaterials`）+ Height-Lerp + SWE 潮汐动态干湿表面（`swe_wetness.comp`）；`GL_RG32F` Min/Max Hi-Z 深度金字塔（`HiZPyramid`）驱动 Two-Pass GPU 遮挡剔除、三帧异步统计回读与 Hi-Z 层次追踪 SSR（保留 7A 指数步进对照）。
  - **世界空间 GI、体积云与 LTC 面光源（Step 14A–14C）**：`128×32×64` 辐射体素 VXGI 锥追踪（可在 F1 与 SSGI 实时切换）；Compute Perlin-Worley 3D 体积云（`4×4` Bayer 时域分帧 + `256×256` 动态云影接入直射光/水体/Froxel/VXGI）；基于 Heitz 拟合表（`LtcAreaLights` + `assets/LTC-LICENSE.txt`）的最多 32 盏矩形 LTC 多边形面光源及石柱/浮板低对比哑光换肤。
  - **GPU 战斗 VFX、WBOIT、折射冰壳与电影运镜（Step 15）**：`CombatVfxSystem` 提供 8,192 槽位 Compute 战斗粒子池、最多 256 条光束/冲击波/拖尾、双目标 WBOIT（`RGBA16F` Accum + `R16F` Reveal）顺序无关半透明合成与带背景折射/色散的低温冰壳（`ice_shell.vert/.frag`），纯渲染层观测不侵入游戏逻辑；`CinematicCamera`（`F9`）提供 4 段 Catmull-Rom 23 秒闭环运镜。
  - **时域防鬼影、SSR 置信度平滑与六方向 VXGI（Step 16A–16B）**：引入 `GL_R8` `ReactiveMask` 与 `TaaHistory` 历史线性深度实现 TAA 反应遮罩与解遮挡剔除；SSR 引入五次平滑置信度函数（`SsrSmoother`）与置信度调试视图；VXGI 在共享 Mip 0 上新增 `±X/±Y/±Z` 六方向各向异性 Mip 链（`vxgi_aniso_mipmap.comp`，约额外 `1.71 MiB`），抑制薄墙漏光并保留各向同性对照。
  - **固定分辨率基准与消融体系（Step 17）**：`RenderingBenchmark` 与 `tools/benchmark_step17.py` 支持 3 固定战斗场景 × 4 档预设 × 10 组消融的独立进程 `1/60 s` 定步回放，输出 P50/P95/P99、CPU Update/Submit、QueueWait、Swap 与独立瓦片灯光直方图诊断。
  - **「灰蕈旧水坝」主题关卡与蘑菇材质体系（Step 18）**：新增 F2/F1 无痛双关卡切换与三套程序化 `256×256` PBR 蘑菇资产（`tools/blender/make_fungi_assets.py`）——宽伞盖非自发光经典鸡油菌暖橙巨伞（`mushroom_glass.glb`，严格 `RT2 = 0`、纯不透明 PBR + 大片伞状实影）、中型果冻次表面菇（`mushroom_jelly.glb`，WBOIT）与 7 朵成簇 MDI 发光小蘑菇（`mushroom_cluster.glb`，7 色迷幻配色 + 夜色萤火局部微光），全蘑菇接入 `F8` 节拍压扁弹跳（含阴影同步与 `m_fungiPrevModels` 速度历史），共鸣地板压暗为神秘微荧光。
  - **真·门中门实时透视传送门与三层大落差重构（Step 19）**：将「灰蕈旧水坝」重构为 Tier 3 高坝（`Y=+1.60/+2.20` + 双泄洪瀑布）→ Tier 1 深河谷（`Y=0.00/+0.75` + 两口深渊泄水井）→ Tier 2 东岸高台（`Y=+0.90/+1.50`）三层大落差；新增两对跨高度配对传送门与跨层流场寻路（高差 `<= 0.35` 悬崖阻断 + 有向传送边 + 瞬移帧 `prevModel / prevJoints` 防 TAA/动态模糊拖影 + 折跃 VFX）；`PortalRenderer` 实现 4 槽位 `GL_RGBA16F` 离屏虚拟相机 + Lengyel (2007) 斜近平面投影裁剪、未抖动裁剪坐标重投影采样、`ReactiveMask`、F1 实时开关/预览窗与独立 `PortalPass` 计时（RTX 5060 2.5K 实测：High `129.7 FPS`、Showcase Ultra `77.5 FPS`）。
- **glTF 2.0 资产管线（统一使用 glTF 2.0 + cgltf）**：
  - 2 个骨骼蒙皮敌人模型：`assets/models/monster.glb`、`assets/models/furmonster.glb`（Blender 4.5 脚本在 `tools/blender/`）。
  - 8 个硬表面 PBR 贴图静态模型：`tower_linear.glb`、`tower_fan.glb`、`tower_pusher.glb`、`tower_puller.glb`、`route_box.glb`、`pillar.glb`、`rubble.glb`、`float_pad.glb`，均由 `tools/blender/make_static_assets.py`（支持 Blender 4.5 与纯 Python 标准库零依赖双模式）程序化生成，内嵌 `256×256` PBR PNG、正交切线帧 `TANGENT.w` 且严格接地 `|minY| < 1e-3`（其中 `pillar.glb` 与 `float_pad.glb` 在 Step 14C 调整为低对比哑光风格）。
  - 3 个「灰蕈旧水坝」程序化蘑菇 PBR 静态模型：`mushroom_jelly.glb`、`mushroom_glass.glb`、`mushroom_cluster.glb`，由 `tools/blender/make_fungi_assets.py` 生成（内嵌 32 张 `256×256` PBR PNG，严格接地 `|minY| < 1e-3`）。
- **自动化验证**：10/10 CTest 单元测试（含 `model_test` 对全部 2 个蒙皮模型 + 11 个静态模型及 111 张内嵌 `256×256` PNG 的校验，及 `route_test` 跨高度传送门与两级活体传送校验），以及 Step 13B–19 实窗渲染基准与零 OpenGL Debug 错误校验。

## 四人分工草案

- A：窗口与 OpenGL context、渲染基础设施、Framebuffer、Shader、实例化与集成构建。
- B：高度图地形、材质混合、光照、阴影、天空盒。
- C：路径、敌人、塔、波次、经济、放置交互、胜负、ImGui 调试面板、关卡数据。
- D：粒子特效、模型导入流程、RTS 相机、音频、性能检查、报告和演示视频。

分工仍需根据进度调整；不要擅自假设所有高级效果都必须进入 Beta。

## 开始工作前的协作约定

1. 先检查仓库当前文件和 Git 状态，不要覆盖或删除已有文件。
2. 先验证编译环境和依赖，再设计项目骨架。
3. 重大架构选择先解释利弊，并优先做最小可运行垂直切片。
4. 每个模块要定义清楚输入、输出、坐标约定和验收方式。
5. 未确认的玩法和技术选择标记为“待决定”，不要默默定死。
6. 修改代码时说明改动、原因、运行方式和验证结果。
7. 不要把密钥、个人绝对路径或无许可素材提交到 Git。
8. 用户偏好中文解释，并希望按步骤学习代码；涉及代码时讲清目标、概念、代码结构、可调整参数和自检问题。

## 构建约定

- 生成器统一使用 Ninja，不绑定 Visual Studio 版本；组员用 VS 2022 或 VS 2026 的 x64 Developer PowerShell 构建。
- 统一使用 vcpkg 的 `x64-windows` triplet。
- 个人本地差异（生成器、路径等）写入被 Git 忽略的 `CMakeUserPresets.json`；修改团队共用的 `CMakePresets.json` 前先在组内讨论。
- 提交遵循 [README 的「提交与分支规则」](README.md#提交与分支规则)：从最新 `main` 开英文短分支，PR 合入 `main`，合并后删除分支，不对共享分支强推。

## 当前待决定事项

- 8×16 是否为最终地图尺寸，以及是否进一步扩展多关卡与高度图连续地形。
- 3 种塔的 2 级升级系统、3 种独立属性敌人、10 波正式关卡哪些属于 Beta 必做。
- 卖塔返还比例最终定为 50%（当前试玩原型）还是 70%（以及是否包含升级费用）。
- 最终原创世界观、画面风格、完整音效与演示视频编排。
