# 3D Tower Defense

四人小组的计算机图形学期末项目：基于 **C++17** 与 **纯 OpenGL 4.5 Core（零非核心扩展）** 制作的 3D 塔防游戏与现代实时渲染引擎。玩法受《明日方舟》启发，包含「经典试验场」与「灰蕈旧水坝」两张 16×8 立体关卡，并内置中文 `F1` 渲染调试与性能分析台。

项目协作约定与架构基线见 [AGENTS.md](AGENTS.md)。

## 快速运行与构建

默认以 **高画质 (High)** 与 **关卡 1：经典试验场** 启动，在 Windows 双显卡环境中请求使用独显。

- **一键运行（Windows）**：双击 `run.bat`（Debug 构建并启动），或运行 `run.bat --release` / `run.bat --build-only`。
- **命令行构建与测试**（CMake 3.25+、Ninja、MSVC、vcpkg `x64-windows`，打开 **x64 Developer PowerShell for Visual Studio**，并将 `VCPKG_ROOT` 指向完整的 vcpkg 检出）。

```powershell
$env:VCPKG_ROOT = "$env:USERPROFILE\vcpkg"
chcp 65001
cmake --preset windows-ninja-release
cmake --build --preset windows-ninja-release
ctest --test-dir build/windows-ninja-release --output-on-failure
.\build\windows-ninja-release\tower_defense.exe
```

全部 10 个无窗口 CTest 均严格独立于 GLFW / OpenGL / ImGui。

## 常用快捷键

| 按键 / 操作 | 功能说明 |
|---|---|
| **F1** | 打开/关闭中文渲染调试台（默认极简演示模式，可展开 4 标签专家模式并导出 ASCII CSV） |
| **F2** | 切换关卡：**关卡 1：经典试验场** ↔ **关卡 2：灰蕈旧水坝**（三层落差 + 传送门 + 蘑菇生态） |
| **F3** | 进入关卡编辑器。左键涂抹，Ctrl+Z / Ctrl+Y 撤销与重做，F3 试玩，Esc 放弃草稿 |
| **F5** | 热重载着色器和当前 JSON 关卡（关卡内容改变时重开） |
| **H** | 摄影模式，隐藏 HUD、调试台和地图交互标记，再按恢复 |
| **F9** | 开启/关闭 Catmull-Rom 电影镜头巡游（支持在 `F1` 开启「暂停时继续巡游」拍子弹时间） |
| **F8** | 节拍动作彩蛋（《朋友的酒》DJ 版，塔、怪物与蘑菇随节拍垂直压扁/弹跳） |
| **1–6 / 0** | 手动切换五种环境（常态 / 涨潮 / 落潮 / 黑暗 / 低温 / 源石风暴）/ 恢复自动时间轴 |
| **空格 / Enter / T / R** | 开波或暂停 / 开波 / 切换 1× 与 2× 倍速 / 重开当前关卡 |
| **V 或 Tab / L** | 显隐敌人流向箭头与风暴 3D 风场 / 切换演示减重 |
| **左键 / 右键拖动 / 滚轮 / WASD / F** | 选卡四方向部署、点塔聚焦与侦察 / 旋转相机 / 缩放 / 平移 / 回到全景 |
| **X 或 Delete / Esc** | 撤退选中单位或清除落石 / 取消部署或关闭详情（空闲时退出） |

## 现代实时渲染架构（纯 OpenGL 4.5 Core）

渲染管线按四大子系统组织，全程采用 DSA 离屏渲染与四帧异步时间戳计时器 `GpuTimer`。

1. **几何与 GPU 驱动裁剪**：静态资产合并至单一 Mega-Buffer，以 4 张 `256×256` `GL_TEXTURE_2D_ARRAY` 驱动单条 `glMultiDrawElementsIndirect`（MDI）；每帧 Compute 构建 `GL_RG32F` Hi-Z 深度金字塔执行 Two-Pass 遮挡剔除；地形采用 4 通道自然哑光 Height-Lerp PBR、切线空间 POM 自阴影与延迟贴花。
2. **光照、阴影与世界空间全局光**：4 级包围球/纹素稳定 CSM + 正交 PCSS、屏幕空间接触阴影与 `2048×2048` 4×4 `Spot Shadow Atlas`；Cook-Torrance PBR + 动态 IBL、`16×16` Compute Tiled 多光源、Heitz (2016) LTC 矩形面光源与 Jimenez (2015) 可分离 SSSS；`128×32×64` 各向异性 6 方向世界空间 VXGI（薄墙抑漏，保留 SSGI 对照）与 Hi-Z 层次 SSR。
3. **物理水体、大气与实时传送门**：`256×128` 虚拟管道浅水流体（SWE 6 子步、泄洪瀑布、深坑排水与交互涟漪）+ 硬件曲面细分（TCS/TES）+ 退潮动态湿润反光；Hillaire (2020) 三 LUT 物理大气、Perlin-Worley 3D 体积云与沙盘云影、`160×90×64` Froxel 3D 时域体积雾；`512×512` 离屏虚拟相机 + Lengyel (2007) 斜近平面裁剪实现“真·门中门”实时透视传送门。
4. **时域、后处理与战斗 VFX**：Halton (2, 3) + 蒙皮 `prevJoints` + Reactive/Disocclusion TAA、McGuire (2012) 动态模糊、聚焦联动 HDR 散景景深、Jimenez Karis/Tent 多级 Bloom、Compute 256-bin 自动曝光、五环境程序化 3D LUT 与 FXAA；渲染层只读观测触发的 GPU 战斗 VFX（软粒子）与 McGuire (2013) WBOIT 折射冰壳。

## 关键性能指标（RTX 5060 Laptop · 2560×1494）

以下数据来自 Release 构建的不同专项基准。三场景基准使用 `1/60 s` 固定步长，预热 60 帧后采样 180 帧。`High Auto` 内部渲染为 `1309×764`，`Ultra` 锁定原生 `2560×1494`。

| 维度 | 实测表现 |
|---|---|
| **典型实战帧率（低温 / 黑暗 / 潮汐）** | `High Auto`：**~164–197 FPS**（`3.7–4.5 ms` GPU）；`Ultra 原生 2.5K`：**~66–99 FPS**（`9.4–14.8 ms` GPU） |
| **灰蕈旧水坝（4 扇 512² 实时传送门 + SSSS）** | `High Auto` **127.0 FPS**（`6.29 ms` GPU，SSSS `0.093 ms`），`Ultra 原生 2.5K` **71.1 FPS**（`12.82 ms` GPU，SSSS `0.313 ms`） |
| **Froxel 3D 体积雾 vs 屏幕空间体积光** | 原生 2.5K `4.609 ms → 0.279 ms`（提速 **16.5×**） |
| **GPU-Driven MDI vs CPU（2,048 带贴图压测）** | `High`：`53.9 → 179.2 FPS`（**3.32×**），Draw Calls 从 `6,160` 压至 `1` |
| **各向异性 6 方向 VXGI（薄墙定量对照）** | 正面溢色 **+63.5%**，墙背漏光 **-56.6%**，新增显存 `1.714 MiB` |

## 核心玩法与程序化资产

- **明日方舟风格策略循环**：费用回复、四方向部署与撤退冷却、地面阻挡反击、推拉位移与重量落坑、箱子改道防堵、功能地板与动态五环境联动。
- **粉羊爆仔**：重甲粉羊死亡后原地爆出 3 只小羊，带 0.55 秒缩放 + 抛跳出生动画，随后继承路线继续进攻。
- **双关卡立体设计**：「经典试验场」覆盖全部基础与环境机制；「灰蕈旧水坝」通过 2 对配对传送门实现三层大落差跨层流场寻路，结合泄洪瀑布与发光果冻蘑菇生态。
- **纯程序化 glTF 2.0 资产（零 Assimp、零无许可素材）**：全部蒙皮怪物、硬表面防御塔、场景物件与蘑菇模型均由 `tools/blender/*.py` 无界面可复现生成（内嵌统一 `256×256` 四通道 PBR PNG，严格接地 `|minY| < 1e-3`），运行时统一由 `cgltf` 加载并由 `model_test` 自动校验。

```powershell
python tools/blender/make_static_assets.py -- assets/models
python tools/blender/make_fungi_assets.py -- assets/models
```

编辑器支持地形、功能格、石柱、涌泉、蘑菇和两对传送门。入口、终点必须连通才能保存或试玩。保存后的英文文件名会自动出现在 F1 / F3 关卡列表和 F2 循环中。

关卡文件位于 `assets/levels/classic.json`、`assets/levels/fungi_dam.json`。默认编辑可执行文件旁的 `assets`，也可设 `TD_ASSET_DIR` 指向仓库的 `assets` 目录直接热重载。缺失关卡文件时会回退至内置版本。无效编辑会在控制台和画面角落提示，当前画面保持可用。

调试启动可设 `TD_START_LEVEL=2`，或设 `TD_START_PRESET=legacy` / `ultra`。Step 17 的固定分辨率回放由 `tools/benchmark_step17.py --exe <Release.exe> --out build/step17` 驱动。

## 提交与分支规则

所有改动均走 **英文短分支 → Pull Request → `main`**，不直接向 `main` 提交或对共享分支强推；提交前确认 `/W4` 零警告、`10/10` CTest 全通过，不提交 `build/`、`.tools/`、`CMakeUserPresets.json`、`imgui.ini`、`*.blend1`、个人路径与无许可素材。
