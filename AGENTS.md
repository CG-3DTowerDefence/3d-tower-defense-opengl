# 项目背景与最终架构基线

我们是四人小组的计算机图形学期末项目：基于 **C++17** 与 **纯 OpenGL 4.5 Core（零非核心扩展）** 制作的 3D 塔防游戏与现代实时渲染引擎。玩法受《明日方舟》启发，已完成完整玩法闭环与覆盖几何、光照、次表面散射、水体大气、时域后处理及实时传送门的现代渲染管线。

## 已定稿的玩法与关卡设计（单一事实来源）

- **地图规格**：锁定 `16 × 8`（横向 16 列、纵深 8 行，1 格 = 1 世界单位，+Y 向上，+Z 朝前），支持多关卡切换（`F2` / `F1` 顶部菜单）：
  - **关卡 1：经典试验场（默认）**：用于完整回归验证与基础机制演示，10 个无窗口 CTest 均基于此关卡保持零回归。
  - **关卡 2：灰蕈旧水坝**：三层大落差立体沙盘（上游高坝 `Y=+1.60` 双泄洪瀑布 → 中游河谷 `Y=0.00` + 薄坝隔墙 + 双深渊排水井 → 东岸高台 `Y=+0.90`），配置 2 对配对传送门与三类程序化发光/果冻蘑菇生态（大橙色宽伞巨菇严格零自发光 `RT2 = 0` + Jimenez SSSS，中小蘑菇呈现夜色萤火局部彩光，全蘑菇支持 `F8` 同步节拍弹跳与阴影律动）。
- **寻路与空间机制**：从终点反推四邻接流场（普通行走限制高度差 `abs(hA - hB) <= 0.35`，配对传送门通过 `exitCell -> entryCell` 有向边跨高度连通）；阻路箱配额制与实时防堵校验。
- **单位与经济规则**：采用明日方舟式费用回复（开局 10 费、上限 99、开波每秒回 1 费）与撤退机制（返还部署费一半向下取整 + 同塔型 10 秒再部署冷却），不采用传统塔防 2 级升级与 70% 卖塔规则。包含直线塔、高台扇形塔、推击手、牵引手、冰霜塔、阻路箱与浮板，支持阻挡反击、推拉重量、功能地板（源石/治疗/加速/深坑/微荧光共鸣蔓延）、可击倒石柱与五种动态环境。
- **相机系统**：全景俯视 + 平移/缩放/旋转 + 点塔平滑聚焦（Focus 模式联动景深）+ `F9` Catmull-Rom 电影巡游轨。

## 已落地的技术栈与渲染管线

- **核心规范**：C++17、**纯 OpenGL 4.5 Core（禁止非 Core 扩展，如 `ARB_bindless_texture`、`EXT_texture_filter_anisotropic`、`glMultiDrawElementsIndirectCount`）**。
- **依赖库**：GLFW、GLAD 4.5、GLM、Dear ImGui（中文化双模式调试台：默认一屏极简演示模式 + 统一互斥调试视图 + 4 标签专家模式）、`cgltf`（统一静态与蒙皮 glTF 2.0，放弃 Assimp）、`stb_image`。
- **四大渲染子系统（均已实现并验证 `/W4` 零警告与实窗零 GL 错误）**：
  1. **几何与 GPU 驱动**：Mega-Buffer + `GL_TEXTURE_2D_ARRAY`（`256×256` 9 级 Mip）+ 64B `std430` `MaterialSSBO` 单条 MDI、Two-Pass `GL_RG32F` Hi-Z 遮挡剔除（3 槽异步栅栏统计）、4 通道自然哑光 Height-Lerp PBR 地形、POM 自阴影、G-Buffer 延迟贴花。
  2. **光照、次表面散射与全局光**：4 级包围球/纹素稳定 CSM + 正交 PCSS（含接收面深度偏移）、接触阴影、`2048×2048` 4×4 Spot Shadow Atlas、`16×16` Compute Tiled 多光源（经 Step 17 消融数据确认无需 Clustered Shading）、Heitz (2016) LTC 面光源、Jimenez (2015) 可分离 SSSS（复用 `RT3.a` 有符号通道、不触碰 `RT3.b` TAA 历史深度，拆离 Diffuse/Specular 仅模糊漫反射，支持巨菇与怪物双 Profile）、`128×32×64` 各向异性 6 方向 VXGI + 近场 Mip 0 防漏光修正（保留 SSGI 与各向同性对照）、Hi-Z SSR（五次连续置信度平滑）。
  3. **水体、大气与传送门**：Compute 虚拟管道浅水流体（SWE 6 子步 + 交互涟漪 + 深坑排水瀑布）+ TCS/TES 硬件曲面细分 + 退潮动态湿润度图、Hillaire (2020) 3-LUT 物理大气 + 动态 IBL、Perlin-Worley 3D 体积云 + 沙盘云影、`160×90×64` Froxel 3D 时域体积雾、65k GPU 风场软粒子、Lengyel (2007) 斜近平面裁剪“真·门中门”实时透视传送门。
  4. **时域、后处理与 VFX**：Halton (2, 3) + 蒙皮 `prevJoints` + Reactive Mask / Disocclusion TAA、McGuire (2012) 动态模糊、聚焦联动 HDR 散景景深、Jimenez Karis/Tent Bloom、Compute 256-bin 自动曝光、五环境程序化 3D LUT、FXAA、渲染层只读观测 GPU 战斗 VFX + McGuire (2013) WBOIT 折射冰壳。

## 资产与数据口径约定

- **零无许可外部素材**：所有静态模型、蘑菇生态、地形 PBR 阵列、3D LUT 与云噪声均由可复现脚本或启动时程序化生成；`assets/models/*.glb` 严格遵循 `|minY| < 1e-3`、单位法线、合法 `TANGENT (w = ±1)` 与统一 `256×256` PBR PNG（`BaseColor` Alpha = 255，`MR` G=Roughness / B=Metallic）。
- **性能测试口径**：所有基准数据均需标注显卡型号（`GL_RENDERER`）、窗口与内部渲染分辨率，横向对比预设开销时必须锁定相同内部分辨率，按预热 60 帧 + 采样 180 帧输出 P50 / P95 / P99 与 CPU 帧耗时（ASCII CSV）。

## 渲染管线集成红线（后续任何改动必须遵守）

1. **统一生命周期总线**：任何带跨帧状态的缓冲（历史帧、流体、湿润度、体素、VFX、蓄水池、传送门）必须接入同一套 `F2` 切关、`R` 重开、窗口缩放/最小化（`0×0` 保护）与 `Space` 暂停冻结钩子（暂停归一化像素误差 `< 1e-4`）。
2. **显式核对 Binding 与 Barrier**：新增 Shader/Compute 必须核对现有 SSBO 与纹理单元占用，调度后按实际消费者发全 `glMemoryBarrier`，杜绝读写竞争与深度反馈环。
3. **GL 状态机出入口自清理**：显式设置并恢复自身触碰的 `glBlendFunci`、`glCullFace`、`glDepthMask`、`glScissor` 与 `glViewport`，不依赖前序 Pass 的遗留状态。
4. **玩法与测试隔离红线**：渲染与 VFX 特性仅只读观测 `Game` 状态，严禁破坏 10 个无窗口 CTest 的零 GL/GLFW/ImGui 依赖特性；任何改动交付前必须验证 Debug/Release `/W4` 零警告、10/10 CTest 全绿与实窗零 OpenGL 错误。

## 构建与协作约定

- 统一使用 **CMake + Ninja + MSVC（VS 2022/2026）+ vcpkg (`x64-windows`)**；个人路径差异写入被 Git 忽略的 `CMakeUserPresets.json`，不修改共用 `CMakePresets.json`。
- 所有提交遵循 [README 的「提交与分支规则」](README.md#提交与分支规则)：从最新 `main` 开英文短分支 → PR → `main`，合并后删除分支，不对共享分支强推；不提交 `build/`、`.tools/`、`imgui.ini`、`*.blend1`、个人绝对路径或无许可素材。
- 用户偏好中文解释，涉及代码改动与评审时需讲清目标、原理、改动范围、可调参数、自检问题与实机验证结果。
