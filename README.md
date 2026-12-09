# 3D Tower Defense

四人小组的计算机图形学期末项目：基于 **C++17** 与 **纯 OpenGL 4.5 Core（零非核心扩展）** 制作的 3D 塔防游戏与现代实时渲染引擎。玩法受《明日方舟》启发，内置「经典试验场」与「灰蕈旧水坝」两张 `16×8` 立体关卡，并集成风格 A（罗德岛战术暗灰 + 电光青/琥珀橙）2.5K 大字号的 `F1` 渲染调试台与 `F3` 自制关卡工作台（支持 `6..32 × 6..24` 任意尺寸与虚空镂空非矩形地形）。

项目协作约定与架构基线见 [AGENTS.md](AGENTS.md)。

## 快速运行与构建

默认以 **高画质 (High，独显默认原生 `1.00` 渲染比例)** 与 **关卡 1：经典试验场** 启动，在 Windows 双显卡环境中请求使用独显。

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
| **F1** | 打开/关闭中文渲染调试台（风格 A 2.5K 清晰大字号、界面缩放 `90%/100%/115%/130%`、常显 3D 方位罗盘、默认极简演示模式，可展开 4 标签专家模式并导出 ASCII CSV） |
| **F2** | 循环切换关卡：**经典试验场** ↔ **灰蕈旧水坝** ↔ `assets/levels/custom/` 中的全部自制关卡（编辑/试玩含未保存改动时自动弹窗防丢档） |
| **F3** | 进入/返回自制关卡工作台（三区布局：顶部工具条 + 左侧关卡库抽屉 + 右侧属性工作台；内置 `▶ 试玩` / `■ 返回编辑 (F3)` 无损闭环） |
| **F3 中按 F1** | 打开编辑预览调试，可对照正常画面、CSM、接触阴影、湿润度、Albedo 和 VXGI / SSGI |
| **F3 编辑态快捷键** | 默认「选择/框选」模式（真 3D 立方体选框），右键短点或 `Esc` 退回选择/清选区；**`X`** 两段式智能删除（有物件/标记先清物件，无物件再抠地形为 `Void` 虚空）；**`R`** 统一旋转（传送门/石柱/粘贴选区 `90°`，蘑菇 `45°`，屏蔽重开）；`Ctrl+C` / `Ctrl+V` 复制粘贴选区；`Ctrl+Z` / `Ctrl+Y` 撤销重做；`Ctrl+S` 原地快存 |
| **F5** | 热重载着色器和当前 JSON 关卡（关卡内容改变时重开） |
| **H** | 摄影模式，隐藏 HUD、调试台和地图交互标记，再按恢复 |
| **F9** | 开启/关闭 Catmull-Rom 电影镜头巡游（支持在 `F1` 开启「暂停时继续巡游」拍子弹时间） |
| **F8** | 节拍动作彩蛋（《朋友的酒》DJ 版，塔、怪物与蘑菇随节拍垂直压扁/弹跳） |
| **1–6 / 0** | 手动切换五种环境（常态 / 涨潮 / 落潮 / 黑暗 / 低温 / 源石风暴）/ 恢复自动时间轴 |
| **空格 / Enter / T / R** | 开波或暂停 / 开波 / 切换 1× 与 2× 倍速 / 实战中重开当前关卡 |
| **V 或 Tab / L** | 显隐敌人流向箭头与风暴 3D 风场 / 切换演示减重 |
| **左键 / 右键拖动 / 滚轮 / WASD / F** | 选卡四方向部署、点塔聚焦与侦察 / 旋转相机 / 缩放 / 平移 / 回到全景 |
| **X 或 Delete / Esc** | 实战中撤退选中单位或清除落石 / 取消部署或关闭详情（空闲时退出） |

## 现代实时渲染架构（纯 OpenGL 4.5 Core）

渲染管线按四大子系统组织，全程采用 DSA 离屏渲染与四帧异步时间戳计时器 `GpuTimer`，并通过 `IRenderModule::OnLevelRebuilt` 统一总线动态适配 `6..32 × 6..24` 任意尺寸地图与 `TileKind::Void` 虚空镂空地形：

1. **几何与 GPU 驱动裁剪**：静态资产合并至单一 Mega-Buffer，以 4 张 `256×256` `GL_TEXTURE_2D_ARRAY` 驱动单条 `glMultiDrawElementsIndirect`（MDI）；每帧 Compute 构建 `GL_RG32F` Hi-Z 深度金字塔执行 Two-Pass 遮挡剔除；地形采用 4 通道自然哑光 Height-Lerp PBR、切线空间 POM 自阴影与延迟贴花（`Void` 格跳过几何体与底座生成以支持浮空岛/断桥）。
2. **光照、阴影与世界空间全局光**：4 级包围球/纹素稳定 CSM（级联距离随地图对角线自适应）+ 正交 PCSS、屏幕空间接触阴影与 `2048×2048` 4×4 `Spot Shadow Atlas`；Cook-Torrance PBR + 动态 IBL、`16×16` Compute Tiled 多光源、Heitz (2016) LTC 矩形面光源与 Jimenez (2015) 可分离 SSSS；`128×32×64` 各向异性 6 方向世界空间 VXGI（固定体素纹理尺寸、世界包围盒随地图重建，跳过 `Void` 地形注入）与 Hi-Z 层次 SSR。
3. **物理水体、大气与实时传送门**：Compute 虚拟管道浅水流体（分辨率按 `min(cols×16, 512) × min(rows×16, 384)` 动态分配，SWE 6 子步、泄洪瀑布、深坑/虚空排水与交互涟漪）+ 自适应 `GL_PATCHES` 硬件曲面细分（TCS/TES）+ 退潮动态湿润反光；Hillaire (2020) 三 LUT 物理大气、Perlin-Worley 3D 体积云与沙盘云影（`std140` UBO `binding = 0` 同步地图覆盖域）、`160×90×64` Froxel 3D 时域体积雾；`512×512` `GL_TEXTURE_2D_ARRAY` 离屏虚拟相机（按当前关卡门数动态分配，最多 8 对 / 16 扇同场彩色门，未使用门不占显存）+ Lengyel (2007) 斜近平面裁剪实现“真·门中门”实时透视传送门，并带主相机视锥/背面剔除与每帧 8 扇离屏预算（远门隔帧复用上一帧图层；`F1` 中可开关背面剔除并调整每帧门预算）。
4. **时域、后处理与战斗 VFX**：Halton (2, 3) + 蒙皮 `prevJoints` + Reactive/Disocclusion TAA、McGuire (2012) 动态模糊、聚焦联动 HDR 散景景深、Jimenez Karis/Tent 多级 Bloom、Compute 256-bin 自动曝光、五环境程序化 3D LUT 与 FXAA；渲染层只读观测触发的 GPU 战斗 VFX（软粒子、空降着陆冲击波与烟尘）与 McGuire (2013) WBOIT 折射冰壳。

## 近期渲染修复

- **F3 删除与撤销**：删除石柱时，原柱底的障碍材质恢复为同高普通地面。完整刷新会清理旧贴花与渲染历史，并按当前场景刷新阴影、浅水障碍和湿润度、GPU 实例与 VXGI。撤销会恢复石柱和原地块。独立障碍地块保留原材质。
- **VXGI 脚边过渡**：漫反射从至少 1.8 个体素外以 Mip 1 或更粗层级采样，石柱、塔、敌人和蘑菇的体素代理按覆盖率柔化边缘。SSAO 继续提供近距离接触遮蔽。各向异性方向混合和薄墙的近场遮挡仍生效。

复现时可在经典试验场退潮场景和灰蕈旧水坝选定同一机位，按空格暂停后在 F1 切换「世界空间全局光 (VXGI)」。检查物体脚边的过渡与墙两侧的反弹光。编辑异常可在 F3 用 F1 切换湿润度、Albedo 和全局光视图，再用 `Ctrl+Z` 对照撤销。

## 关键性能指标（RTX 5060 Laptop · 2560×1494）

以下是不同阶段 Release 构建的历史专项基准。三场景基准使用 `1/60 s` 固定步长，预热 60 帧后采样 180 帧。`High Auto` 内部渲染为 `1309×764`，`Ultra` 锁定原生 `2560×1494`。

| 维度 | 实测表现 |
|---|---|
| **典型实战帧率（低温 / 黑暗 / 潮汐）** | `High Auto`：**~164–197 FPS**（`3.7–4.5 ms` GPU）；`Ultra 原生 2.5K`：**~66–99 FPS**（`9.4–14.8 ms` GPU） |
| **灰蕈旧水坝（4 扇 512² 实时传送门 + SSSS）** | `High Auto` **127.0 FPS**（`6.29 ms` GPU，SSSS `0.093 ms`），`Ultra 原生 2.5K` **71.1 FPS**（`12.82 ms` GPU，SSSS `0.313 ms`） |
| **Froxel 3D 体积雾 vs 屏幕空间体积光** | 原生 2.5K `4.609 ms → 0.279 ms`（提速 **16.5×**） |
| **GPU-Driven MDI vs CPU（2,048 带贴图压测）** | `High`：`53.9 → 179.2 FPS`（**3.32×**），Draw Calls 从 `6,160` 压至 `1` |
| **各向异性 6 方向 VXGI（薄墙定量对照）** | 正面溢色 **+63.5%**，墙背漏光 **-56.6%**，新增显存 `1.714 MiB` |

## 核心玩法、自制关卡工作台与程序化资产

- **明日方舟风格策略循环**：费用回复、四方向部署与撤退冷却、地面阻挡反击、推拉位移与重量落坑/落虚空、箱子改道防堵、功能地板与动态五环境联动；支持高空飞行敌人（仅高台扇形塔与冰霜塔可对空）、空降兵（地面预警圈 + 高空俯冲 + 落地冲击波）以及粉羊重甲死亡爆出 3 只小羊。
- **围栏战术地形**：新增 `TileKind::Fence` 低矮工业护栏（枪灰立柱 + 双道琥珀警戒横杆，同高相邻格自动合并外圈、单格高度可调）；地面干员可正常部署并攻击路过敌人，高台干员不可；地面敌人绕行/不可进入、空降落点禁用、飞行敌人越过、推拉撞到边界即停，水体按平地床高照常流过（不产生干圈）。
- **双内置立体关卡**：「经典试验场」覆盖全部基础与环境机制；「灰蕈旧水坝」通过 2 对配对传送门实现三层大落差跨层流场寻路，结合泄洪瀑布与发光果冻蘑菇生态。自制关卡最多可布置 8 对（16 扇）任意配色的配对传送门，支持多段连续传送。
- **第一个近战小怪**：使用已获授权角色模型 `chiikawa.glb`（源 `chiikawa.blend`），含 `Idle / Walk / Attack` 蒙皮动画、透明脸部贴花与接地归一化。
- **第二个近战小怪**：使用提供的 IP 设计模型 `zhang_xiaozhen.glb`（源 `zhang_xiaozhen.blend`），含盘子 / 身体 / 帽子三段骨骼与 `Idle / Walk / Attack` 蒙皮动画。
- **`F3` 自制关卡工作台**：
  - **自由地图与机制**：支持 `6..32 × 6..24` 无损缩扩与新建、`TileKind::Void` 虚空雕刻、多地面口/高台飞行口/空降落点与多基地（`M ≠ N`）、自定义怪物模板（外观/染色/缩放/血量/移速/重量/飞行/免疫深坑/扣血）、时间轴波次与 `Waypoints` 路径点（含停留时长与 3D 折线预览）以及本关元数据（中文名 `displayName`、开局费用 `initialCost`、基地生命 `initialBaseHp`）。
  - **创作效率与防丢档**：左侧多关卡库（内置模板只读保护 + 一键派生、独立 `assets/levels/custom/` 目录新建/复制/重命名/删关）、防丢档三件套（未保存 `*` 切关弹窗拦截、`Ctrl+S` 原地快存、每 30 秒静默备份 `.autosave.json` 一键恢复）、框选 `Ctrl+C / Ctrl+V` 与左右/上下镜像、3D XYZ 方位罗盘、传送门 3D 半透明门框+前向箭头悬停预览与真 3D 立方体选框；地形笔刷与批量工具栏均新增「围栏 (敌不可达)」，选框、悬停、`X` 删除、复制粘贴、镜像与撤销重做全部无缝支持。
  - **8 色配对传送门工作流**：传送门笔刷提供 8 个带颜色方块与状态徽标（`空` / `仅入口 A` / `已配对 ✓`）的配对槽，放完一对自动推进到下一个空槽；右侧属性栏可对整对使用 `ImGui::ColorEdit3` 自定义配色（带「默认色」恢复并纳入 `Ctrl+Z`），编辑态在 A↔B 之间绘制同色半透明 3D 弧线，8 对同场也一目了然。
- **glTF 2.0 资产**：防御塔、静态场景道具和蘑菇可由 `tools/blender/*.py` 无界面复现。角色模型使用单独的蒙皮资源，运行时统一由 `cgltf` 加载。`model_test` 校验程序化资产的接地、切线与 PBR 贴图约束。

```powershell
python tools/blender/make_static_assets.py -- assets/models
python tools/blender/make_fungi_assets.py -- assets/models
```

内置关卡位于 `assets/levels/classic.json`、`assets/levels/fungi_dam.json`，自制关卡保存于 `assets/levels/custom/*.json`（支持 `Ctrl+S` 保存未连通或空出入口半成品草稿，`▶ 试玩` 时自动校验起点、基地与连通性）。默认读写可执行文件旁的 `assets`，也可设 `TD_ASSET_DIR` 指向仓库的 `assets` 目录直接热重载。

调试启动可设 `TD_START_LEVEL=2`，或设 `TD_START_PRESET=legacy` / `ultra`。Step 17 的固定分辨率回放由 `tools/benchmark_step17.py --exe <Release.exe> --out build/step17` 驱动。

## 提交与分支规则

所有改动均走 **英文短分支 → Pull Request → `main`**，不直接向 `main` 提交或对共享分支强推；提交前确认 `/W4` 零警告、`10/10` CTest 全通过，不提交 `build/`、`.tools/`、`CMakeUserPresets.json`、`imgui.ini`、`*.blend1`、个人路径与无许可素材。
