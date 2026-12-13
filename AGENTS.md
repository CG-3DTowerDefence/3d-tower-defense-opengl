# 项目背景与最终架构基线

我们是四人小组的计算机图形学期末项目：基于 **C++17** 与 **纯 OpenGL 4.5 Core（零非核心扩展）** 制作的 3D 塔防游戏与现代实时渲染引擎。玩法受《明日方舟》启发，已完成完整玩法闭环、覆盖几何/光照/次表面散射/水体大气/时域后处理及实时传送门的现代渲染管线，以及支持任意尺寸与非矩形地形创作的风格 A `F3` 自制关卡工作台。

## 已定稿的玩法与关卡设计（单一事实来源）

- **地图规格与关卡库**：世界坐标以地图中心 `(0, 0)` 对齐（1 格 = 1 世界单位，+Y 向上，+Z 朝南），内置与自制关卡均支持 **`cols ∈ [6, 32]`、`rows ∈ [6, 24]` 任意尺寸**、**`TileKind::Void` 虚空镂空**（浮空岛/断桥/非矩形地形）与 **`TileKind::Fence` 围栏格**（低矮工业护栏：地面干员可部署、敌人不可达），支持多关卡切换（`F2` / `F1` / `F3` 左侧关卡库）：
  - **五张默认内置关（只读）**：`assets/levels/*.json` 按文件名升序编号，顺序为「往昔难忆」「畸症」「神出鬼没」「哨兵」「JT8-3」。启动进入第 1 关，`F2` 在五关内循环。F3 可从内置模板派生自制关。
  - **历史回归夹具**：「经典试验场」与「灰蕈旧水坝」的 JSON 位于 `tests/fixtures/`，供 `route_test` 核对解析兼容性。旧版两波规则仅用于显式加载的内存测试与演示关卡。
  - **自制关卡库（`assets/levels/custom/*.json`）**：支持自定义中文标题 `displayName`、开局费用 `initialCost`（默认 10）、基地生命上限 `initialBaseHp`（自制关和新内置关默认 30）、石柱/蘑菇持久化 `yawDegrees` 以及 `"void"` 虚空格与半成品空出入口 `[]` 草稿无损往返。
- **配对传送门（最多 8 对 / 16 扇）**：每对占用唯一 `id ∈ [0, 7]`（字母 `A..H`），由 `entryCell/exitCell` 与朝向组成有向跨层边；每对独立 `color`，JSON 的 `"color"` 为可选字段（缺省按配对索引取 8 色默认调色板 `#2BBCE8 / #B65CFF / #F29938 / #32D980 / #F2485B / #FFD447 / #4D7CFF / #FF6BB5`），灰蕈旧水坝测试夹具保留原有两对配色；同一 `id` 或重复端点一律拒绝，超过 8 对/非法 id 在解析期报错。
- **寻路与空间机制**：
  - 确立 **`groundSpawns` 与 `goals` 数组为唯一真相源**（严禁在数组为空时隐式回退旧 `entryCell`/`goalCell` 坐标产生幽灵门）；支持不对等多出入口与多基地（`M ≠ N`）、高台飞行口（`airSpawns`）与空降兵（`SpawnSourceType::Airdrop`，地面橙红预警圈 + 0.55s 高空俯冲 + 落地冲击波 VFX）。
  - 从全部 `goals` 反推多源四邻接流场（普通行走限制高度差 `abs(hA - hB) <= 0.35`，配对传送门通过 `exitCell -> entryCell` 有向边跨高度连通）；支持自定义 `Waypoints` 路径点（含 `waitSeconds` 停留）；`TileKind::Void` 对地面单位不可通行/不可部署且推入即坠落击杀，飞行单位可正常飞越；阻路箱配额制与实时防堵校验。
  - **围栏能力统一口径（`MapGrid.h` 的 `IsGroundWalkable / IsGroundDeployable / IsHighGroundDeployable / CanAirdrop`）**：`TileKind::Fence` 的 `IsGroundWalkable = false`（RouteField 视作障碍绕行、流场不可达）、`IsGroundDeployable = true`（地面干员 Line/Pusher/Puller/Frost 可部署，`Fan` 高台返回 `WrongHeight`）、`IsHighGroundDeployable = false`、`CanAirdrop = false`（空降落点与 JSON 解析双重拒绝，防止落地卡死）；推拉位移经 `WalkableForRecovery` 统一拦截，撞到围栏边界即停在界外；水体 `TerrainHeight` 按平地床高处理，护栏镂空不阻水。
- **单位与经济规则**：采用明日方舟式费用回复（上限 99、开波每秒回 1 费）与撤退机制（返还部署费一半向下取整 + 同塔型 10 秒再部署冷却），不采用传统塔防 2 级升级与 70% 卖塔规则。包含直线塔、高台扇形塔（对空）、推击手、牵引手、冰霜塔（对空）、阻路箱与浮板，支持阻挡反击、推拉重量、自定义怪物数值模板（外观/染色/缩放/血量/速度/飞行/免疫深坑/目标扣血）、粉羊爆仔、功能地板（源石/治疗/加速/深坑/微荧光共鸣蔓延）、可击倒石柱与五种动态环境。
- **`F3` 自制关卡工作台交互规范**：
  - **RimWorld 式底部架构**：移除右侧常驻属性长墙，改为「精简顶部状态条（关卡库开关 / 关卡名 + 未保存 `*` + 连通徽章 / 撤销重做 / `Ctrl+S` / `▶ 试玩`）+ 贴底 1 行 7 分类主栏（`1 选择`…`7 关卡设置`，数字键 1–7 秒切且输入框激活时屏蔽）+ 主栏正上方横向图形子面板（地形 7 卡 / 出入口与空降 / 8 色传送门槽 / 摆件卡 / 关卡设置）+ 左下角按需属性卡（未选中完全隐藏，单选/框选自适应高度，自动避让 3D XYZ 罗盘与左侧关卡库抽屉）」；默认「选择/框选」模式，右键短点或 `Esc` 收起子面板并退回 `[1 选择]`（空选区再按 `Esc` 退出编辑器）。
  - **结构化波次运行时与图形化轨道**：`Wave` + `WaveTrigger`（`AfterTime` / `PreviousWaveCleared` / `RemainingAtMost` / `TargetDefeated` / `ObstacleDestroyed`，均支持延迟与可选 `maxWaitSeconds` 保底，枚举预留机关/石柱/水位扩展）驱动自定义关卡；旧版扁平 `spawnEvents` 解析后自动映射为等价单波，刷怪时序零回归。`[6 波次轨道]` 显示波次分段、金色菱形判定点、地面/飞行/空降徽章色块（`Elite` 琥珀金边 / `Boss` 亮紫边，悬停显示详细数值），拖动色块按 `0.5s` 吸附改相对时间，点击色块仅高亮该组完整 3D 路线并压暗其他流场，支持复制组/整波与带标签筛选的怪物卡片网格。
  - **防丢档三件套 + 无损试玩闭环**：未保存脏标记 `*` + 切关/新建/`F2`/`Esc` 拦截确认窗、`Ctrl+S` 原地快存（只读内置关自动转另存为自制关，支持半成品草稿）、每 30 秒静默自动备份 `assets/levels/custom/.autosave.json`；点击 `▶ 试玩` 在内存中快照草稿直接进实战，随时按 `F3` 或右上角 `■ 返回编辑 (F3)` 完整恢复未保存编辑态（缺失起点/基地或断路时拦截试玩并弹出提示）。
  - **3D 编辑增强与统一快捷键**：真 3D 立方体选框与悬停框（贴合每格实际块体高度、半透明电光青盒面 + 12 条锐利棱线，退出严格恢复 GL 状态）；视口左下角随相机联动的 3D XYZ 方位罗盘（`+X 东 / +Y 上 / +Z 南 / -X 西 / -Z 北`，`EditorGizmoBottomInset()` 自动避让底部 UI）；传送门笔刷悬停实时渲染半透明门框与前向 3D 箭头；**`Alt + 左键`** 吸管（吸取地形类型/高度并顺滑切到地形笔刷）；**`[` / `]`（兼容 `PgDn` / `PgUp`）** 对选中格统一或对地形笔刷目标高度升降 `±0.25`（单步入 `Ctrl+Z`，走 `Refresh::Full`）；编辑态按 **`X`** 执行两段式智能删除（有物件/标记先清物件保地形，无物件再删地形为 `Void`，屏蔽 `Delete`）；按 **`R`** 统一旋转（传送门/石柱/贴花/粘贴选区 `90°`，蘑菇与新增 3D 摆件 `45°`，屏蔽重开）；支持框选 `Ctrl+C / Ctrl+V` 复制粘贴及左右/上下镜像（全部单步入 `Ctrl+Z` 撤销栈）；地形笔刷「围栏 (敌不可达)」与批量「围栏」按钮均走 `Refresh::Full -> OnLevelRebuilt` 全管线刷新，选框/悬停/复制粘贴/镜像/撤销重做自动支持。
  - **8 色传送门配对槽**：传送门笔刷下提供 8 个带颜色方块与状态徽标（`空` / `仅入口 A` / `已配对 ✓`）的配对槽，点击切换当前配对，放完一对自动推进到下一个空槽；选中属性卡中可用 `ImGui::ColorEdit3` 修改整对配色、「默认色」恢复调色板值，并纳入 `Ctrl+Z`；编辑态在每对 A↔B 之间绘制同色半透明拱形 3D 弧线（带轻微拱高、不写深度），退出 `F3` 进入游玩后自动隐藏。
  - **镂空立方体出入口**：地面出怪口（绯红 `#F2485B`）、飞行出怪口（橙紫 `#FF7A38`，悬空 + 引导束）、基地终点（电青 `#2BBCE8`）使用 `Primitives.cpp` 程序化 `0.86 × 0.86 × 0.86` 镂空立方体（12 根结构棱柱 + 内框 + 微发光能量核心，零外部资产），完整接入 G-Buffer、CSM/Spot Shadow、VXGI 代理、传送门离屏视图与 F3 放置悬停 3D 预览，0 门体时无残留。
- **相机系统**：全景俯视（随地图尺寸自动收敛焦距与平移/缩放边界）+ 平移/缩放/旋转 + 点塔平滑聚焦（Focus 模式联动景深）+ `F9` Catmull-Rom 电影巡游轨。

## 已落地的技术栈与渲染管线

- **核心规范**：C++17、**纯 OpenGL 4.5 Core（禁止非 Core 扩展，如 `ARB_bindless_texture`、`EXT_texture_filter_anisotropic`、`glMultiDrawElementsIndirectCount`）**。
- **依赖库**：GLFW、GLAD 4.5、GLM、Dear ImGui（统一 `UiTheme.h` 风格 A 罗德岛战术暗灰 + 电光青 `#2BBCE8` / 琥珀橙 `#F29938`，`msyh.ttc` + `seguisym.ttf` 2.5K 锐利大字号与 `90%/100%/115%/130%` 界面缩放，`F1` 双模式调试台 + `F3` 底部工作台）、`cgltf`（统一静态与蒙皮 glTF 2.0，放弃 Assimp）、`stb_image`。
- **四大渲染子系统（均已通过 `IRenderModule::OnLevelRebuilt` 适配任意 `6..32 × 6..24` 地图与 `Void` 镂空，验证 `/W4` 零警告与实窗零 GL 错误）**：
  1. **几何与 GPU 驱动**：Mega-Buffer + `GL_TEXTURE_2D_ARRAY`（`256×256` 9 级 Mip）+ 64B `std430` `MaterialSSBO` 单条 MDI、Two-Pass `GL_RG32F` Hi-Z 遮挡剔除（3 槽异步栅栏统计）、4 通道自然哑光 Height-Lerp PBR 地形（`Void` 跳过方块与底座板）、POM 自阴影、G-Buffer 延迟贴花、动态尺寸地面特效纹理。
  2. **光照、次表面散射与全局光**：4 级包围球/纹素稳定 CSM（随地图对角线动态放宽覆盖距离）+ 正交 PCSS（含接收面深度偏移）、接触阴影、`2048×2048` 4×4 Spot Shadow Atlas、`16×16` Compute Tiled 多光源（经 Step 17 消融数据确认无需 Clustered Shading）、Heitz (2016) LTC 面光源、Jimenez (2015) 可分离 SSSS（复用 `RT3.a` 有符号通道、不触碰 `RT3.b` TAA 历史深度，拆离 Diffuse/Specular 仅模糊漫反射，支持巨菇与怪物双 Profile）、`128×32×64` 各向异性 6 方向 VXGI（恒定显存、动态世界范围与体素步长，漫反射近场 Mip 1 下限、薄墙前层遮挡与软代理覆盖率，跳过 `Void` 注入）、Hi-Z SSR（五次连续置信度平滑）。
  3. **水体、大气与传送门**：Compute 虚拟管道浅水流体（按 `min(cols×16, 512) × min(rows×16, 384)` 动态分配，SWE 6 子步 + 交互涟漪 + 深坑/虚空排水瀑布）+ 自适应 `GL_PATCHES` TCS/TES 硬件曲面细分 + 退潮动态湿润度图、Hillaire (2020) 3-LUT 物理大气 + 动态 IBL、Perlin-Worley 3D 体积云 + 沙盘云影（`std140` UBO `binding = 0` 同步 `CloudShadowBounds`）、`160×90×64` Froxel 3D 时域体积雾、65k GPU 风场软粒子（切关重置边界）、Lengyel (2007) 斜近平面裁剪“真·门中门”实时透视传送门（`512×512` `GL_TEXTURE_2D_ARRAY` 按当前门数动态分配、0 门零显存；主相机视锥 + 背面剔除，最近 8 扇每帧更新、更远可见门隔帧复用上一帧图层；`F1` 可开关背面剔除并调整每帧门预算）。
  4. **时域、后处理与 VFX**：独显高画质预设默认原生 `1.00` 渲染比例、Halton (2, 3) + 蒙皮 `prevJoints` + Reactive Mask / Disocclusion TAA、McGuire (2012) 动态模糊、聚焦联动 HDR 散景景深、Jimenez Karis/Tent Bloom、Compute 256-bin 自动曝光、六套程序化 3D LUT（含黄昏调色）、FXAA、渲染层只读观测 GPU 战斗 VFX（含空降冲击波与烟尘）+ McGuire (2013) WBOIT 折射冰壳。

## 资产与数据口径约定

- **关卡氛围数据**。`defaultAtmosphere.preset` 和 `defaultAtmosphere.tideLevel` 是可选 JSON 字段。缺省读取 JSON 的环境状态和旧版默认参数。局内环境没有快捷键或波次时轴覆盖，F1 保留手动渲染调试。五套预设分别为 `clear_daylight`、`neon_rain_night`、`tidal_dam`、`frozen_tundra`、`dusk_ruins`。`MakeAtmospherePreset` 写入初始参数，存档保存微调后的数值。`VisualEnvironment` 与 `VisualWeather` 负责渲染表现，战斗读取原 `Environment::State()`。潮汐预设显式开启涨潮并设置初始水位，仅启用且显式配置的 `springs` 注水。空数组不生成备用泉眼。
- **程序化场景层**。`sceneProps` 支持 `Searchlight`、`Container`、`Barricade`、`OriginiumCrystal`、`IceCrystal`、`BoulderCluster`、`BeaconTower`。`surfaceDecals` 支持 `HazardStripe`、`Crack`、`ScorchCrater`、`OriginiumMark`、`TacticalArrow`。每格每层最多一个，实体格允许摆放，虚空和深坑拒绝。两层均持久化类型、坐标、角度、缩放和可选镜像状态，摆件另存颜色。装饰层对寻路、部署与碰撞透明。
- **美术基线**。场景网格在 `Primitives.cpp` 生成，贴花形状在 `decal.frag` 定义。保持自然哑光、低频材质与清晰体块，使用克制的自发光和地表印记。
- **零无许可外部素材**：所有静态模型、蘑菇生态、地形 PBR 阵列、3D LUT 与云噪声均由可复现脚本或启动时程序化生成；`assets/models/*.glb` 严格遵循 `|minY| < 1e-3`、单位法线、合法 `TANGENT (w = ±1)` 与统一 `256×256` PBR PNG（`BaseColor` Alpha = 255，`MR` G=Roughness / B=Metallic）。
- **性能测试口径**：所有基准数据均需标注显卡型号（`GL_RENDERER`）、窗口与内部渲染分辨率，横向对比预设开销时必须锁定相同内部分辨率，按预热 60 帧 + 采样 180 帧输出 P50 / P95 / P99 与 CPU 帧耗时（ASCII CSV）。

## 渲染管线集成红线（后续任何改动必须遵守）

1. **统一生命周期总线**：任何带跨帧状态或地图尺寸相关的缓冲（历史帧、流体、湿润度、体素、云影、VFX、蓄水池、传送门、天气粒子）必须接入同一套 `IRenderModule` 生命周期总线（`F2` 切关、`F3` 重建、`R` 重开、窗口缩放/最小化 `0×0` 保护、`Space` 暂停归一化像素误差 `< 1e-4`）。
2. **显式核对 Binding 与 Barrier**：新增 Shader/Compute 必须核对现有 UBO（`binding = 0` 为 `CloudShadowBounds`）、SSBO 与纹理单元占用，调度后按实际消费者发全 `glMemoryBarrier`，杜绝读写竞争与深度反馈环。
3. **GL 状态机出入口自清理**：显式设置并恢复自身触碰的 `glBlendFunci`、`glCullFace`、`glDepthMask`、`glDepthTest`、`glScissor`、`glViewport`、VAO 与 Shader Program，不依赖前序 Pass 的遗留状态。
4. **玩法与测试隔离红线**：渲染与 VFX 特性仅只读观测 `Game` 状态，严禁破坏 29 个无窗口 CTest 的零 GL/GLFW/ImGui 依赖特性；任何改动交付前必须验证 Debug/Release `/W4` 零警告、29/29 CTest 全绿与实窗零 OpenGL 错误。

## F3 重建与 VXGI 回归约定

- `[5 摆件]` 有「3D 摆件」和「地表贴花」页签。新增 3D 摆件 `R` 转 `45°`，贴花 `R` 转 `90°`。单选调整缩放和摆件颜色，镜像同时反射模型或图案及朝向。复制、粘贴、镜像、`X` 删除、撤销重做和试玩共享 `LevelData` 快照。`[6 波次轨道]` 维持前置标签、青色节拍组、琥珀来源组和紫绿怪物路径组，语义按钮样式成对出栈。`[7 关卡设置]` 以色块预览应用预设，保留手调控件。
- 新增摆件接入主视图不透明几何、CSM／聚光阴影、VXGI 代理和传送门前向视图。探照灯与现有聚光灯共享 16 槽预算和 Froxel 光束。源石在 `RT2` 写暖色发光并注入体素。冰晶底座进 G-Buffer，晶体在主视图走 WBOIT 折射，在门内走透明混合。
- 地表贴花主视图使用复制深度的延迟贴花通道，门内使用同一图案按地形高度做平面投影。完整重建清理旧贴花、模型相关缓存及聚光灯槽。回归时在同一关卡放齐七种摆件和五种贴花，核对 `X` 后的渲染计数为零、撤销后恢复，以及两种窗口尺寸下的暂停和布局。
- F3 完整刷新按 `OnResetHistory()` → `OnLevelRebuilt(const Game&)` 顺序收口。贴花按当前帧重建并跳过 `Void`，阴影、MDI、浅水障碍与湿润历史、VXGI 和时域缓存按当前关卡刷新。保持这些清理逻辑在渲染生命周期内。
- 编辑删除石柱时，仅实际移除石柱才允许把其 `Obstacle` 底座转为同高 `Ground`。独立障碍继续保留原材质，撤销通过快照恢复物件与底座。变更后要核对剩余石柱、涌泉、蘑菇、传送门与 `Void`，并用 F3 的 F1 预览对照湿润度、Albedo、阴影和 GI。
- VXGI 体素步长由当前关卡世界包围盒逐轴推导。重建时清空共享体素和现有六方向 Mip。锥追踪使用归一化坐标三线性采样，六方向按体素空间的单位方向分量平方混合。漫反射从至少 1.8 个最大轴体素步长外开始，常规采样层级至少为 Mip 1。物件代理按体素覆盖率注入，实体地形保留完全不透明标记，薄墙追踪用前层阻断穿透。VXGI 仅叠加间接光，脚底接触遮蔽由 SSAO 提供。IGN 相位在 `Space` 暂停时锁定。
- 验证 VXGI 时应同时检查最终画面和间接光调试视图，在固定机位比较开关，并分别核对薄墙前侧反弹与背侧漏光。历史性能与薄墙数据按对应版本记录。

## 构建与协作约定

- 统一使用 **CMake + Ninja + MSVC（VS 2022/2026）+ vcpkg (`x64-windows`)**；个人路径差异写入被 Git 忽略的 `CMakeUserPresets.json`，不修改共用 `CMakePresets.json`。
- 所有提交遵循 [README 的「提交与分支规则」](README.md#提交与分支规则)：从最新 `main` 开英文短分支 → PR → `main`，合并后删除分支，不对共享分支强推；不提交 `build/`、`.tools/`、`imgui.ini`、`*.blend1`、个人绝对路径或无许可素材。
- 用户偏好中文解释，涉及代码改动与评审时需讲清目标、原理、改动范围、可调参数、自检问题与实机验证结果。

## 构建、测试与实窗验证操作口径（踩坑记录，必须按此执行）

### 1. 构建与测试

- **必须用 `danger-full-access`**（`workspace-write` 下 ninja 会无输出卡死，或 vcpkg 锁文件报 `Access denied`）。
- 顺序固定：先 `vcvars64.bat`，再 `D:\mingw64\bin\ninja.exe -C build/windows-ninja-debug`（不要用 `Get-Command cmake` 找到的 mingw cmake 直接驱动 MSVC 构建目录）。
- 测试前设 `TEMP` / `TMP` = `<repo>\build\tmptest`，否则 `route_test` 会以 `0x80000003` 静默崩溃。
- Release 离线配置：`-DVCPKG_MANIFEST_INSTALL=OFF -DVCPKG_INSTALLED_DIR=<repo>/build/windows-ninja-debug/vcpkg_installed`。
- 启动游戏用 `Start-Process -RedirectStandardOutput/-RedirectStandardError`，否则子进程继承管道会把命令挂住。

### 2. 截图（历史最大坑）

- 必须先 `SetProcessDPIAware()`。不调用时 PowerShell 是 DPI-unaware，`GetClientRect` 只返回 `1706×996`，而实际窗口是 `2560×1494`，于是底栏「消失」、右侧按钮「缺失」——其实是截歪了。
- 正确流程：`SetProcessDPIAware()` → `GetClientRect` + `ClientToScreen` → `Graphics.CopyFromScreen` 保存 PNG。
- 目前已能稳定截出 `2560×1494` 与 `1280×720` 两种实窗。

### 3. 键鼠注入（第二大坑）

- `PostMessage` / `SendKeys` 不可靠，`SetForegroundWindow` 也可能「返回成功但没真前台」。
- 稳定做法：`AttachThreadInput` + `SetForegroundWindow`，然后校验 `GetForegroundWindow() == 目标 HWND`，再用 `keybd_event` / `SetCursorPos` + `mouse_event`。
- `F3 = 0x72`；数字切换分类 = `0x31..0x37`；`Space` 在 Build 阶段第一次是开波，第二次才是暂停。
- 鼠标坐标必须用扣除标题栏后的 client 坐标，再 `ClientToScreen` 转屏幕坐标。

### 4. 验收口径

- `TOTAL_GL_ERRORS` 只在 Debug 构建退出时打印；必须用 `WM_CLOSE` 正常关窗后再读 `game.out.log`。
- 暂停像素误差：抓两帧 PNG，用 Pillow / numpy 计算 `abs(a-b)/255`。
- 交付前一律核验：Debug/Release `/W4` 零警告 + 29/29 CTest 全绿 + 实窗 `TOTAL_GL_ERRORS=0` + 暂停像素误差 0 + `2.5K` 与 `1280×720` 两种布局截图。

### 已取得的验收基线

- Debug / Release `/W4`：0 警告。
- CTest：29/29 全绿。
- 实窗：`TOTAL_GL_ERRORS = 0`。
- 暂停像素误差：`max = 0.0`、`mean = 0.0`。
- 布局截图：`2560×1494` 与 `1280×720` 两套均已归档于 `build/`。

## R2-D 冻结契约

- x64 开发环境先运行 vcvars64.bat，配置和构建前均执行 `chcp 65001`。双配置命令见 README。按配置运行 `ninja -C build/windows-ninja-debug` 和 `ctest --test-dir build/windows-ninja-debug --output-on-failure`，Release 替换目录后缀。用 Ninja 的 `-t deps` 核实公共头依赖。若 MSVC 包含前缀乱码，按 UTF-8 重新生成干净配置，避免漏编。
- 保留 60 Hz 确定性、战斗及 Reset 零分配、冻结与外力解耦、跨代弹道归属、隐匿波及和 Stasis 计时。检查 fixed_timestep_test 与 combat_no_alloc_test。Enemy 仍为 MSVC x64 736 B，拆分仅见 docs/R2-12-enemy-memory-analysis.md。
- 17 原型与 20 基础模板使用 EnemyRegistry.cpp 的映射，禁止改变 Legacy 四模板顺序。身份可缺省，显式身份须校验能力与变体，存储完整快照。关卡内引用使用本地索引。结构化波次保留非默认负激活时间，ObstacleDestroyed 按格监听真实破坏，首波禁用。同步维护注册与 JSON 两项测试。
- 封版需重新链接两套战斗实窗，在 1280×720 MDI 和 2560×1494 常规路径分别验证冰壳、治疗束、刀光、XPBD 暂停，八组最大差和均值差均为零。另验正式程序开波暂停与正常退出，读 Debug GL 计数。

## R2-E 回归约定

- 关卡文件与自动备份上限均为 1 MiB。编辑器导入使用 LevelConfig::NormalizeTimeline，模板删除使用 TryRemoveEnemyTemplate。失败时保留原预览与草稿，坏关卡按文件隔离。
- 路径查询不能推进路点游标。入口只允许传送，先处理路点等待与指定卸载。动态实体占用必须保护空降落点及强制位移剩余扫掠路径。精准狙击允许补击零血石柱。
- 源石永久 DoT 每段有效时间只消耗一次。首次 0.30 秒，随后 1 秒，冻结继续、Stasis 暂停。普通伤害及持续伤害统一走 DamageEvent。未兑现的死亡生成计入清场条件。千骑位图与组槽计入 CombatCapacity 并原地重置。
- 每次同时核验 level_persistence_safety_test、dynamic_topology_test、combat_lifecycle_test 和原 23 项。关卡夹具遵守每组 200 人、路点等待 60 秒和激活时间 3600 秒上限。

## Phase 1（F3）封版基线

- `LevelEditor.cpp` 负责 ImGui 交互。`LevelEditorData.cpp` 与 `LevelEditorData.h` 承载无窗口编辑操作。生产程序与三项编辑器测试共用实现，保持 `editor_test_core` 与 ImGui、GLFW、GLAD、OpenGL、SceneRenderer 隔离。
- `editor_template_test` 检查注册表掩码、四套旧模板延迟物化、索引重排与撤销。`editor_wave_test` 检查时间轴、激活边界、路点、触发器与容量。`editor_obstacle_test` 检查障碍联动、保存与备份字节上限、导入与试玩回滚、三波战斗和返回编辑。使用 Release 仍执行的计数式 CHECK，连同原 26 项在两种配置各跑 29/29。
- 模板字段权限遵循 EnemyRegistry，连续编辑只记一次快照，撤销上限 25 步。地图拾取互斥，删首波、删障碍与缩图不得破坏监听或卸载引用。保留有效预览与草稿的独立状态。
- 复测 1280×720 MDI 与 2560×1494 常规路径。检查模板目录、变体、滚动、波组高级参数、破障石属性、错误栏和中文字体。比较同场景进入编辑器前及关闭编辑叠加层后的完整帧，继续执行 R2 的八组暂停对照和正式程序开波暂停验证。

## Phase 2A 水体封版约定

- `TerrainHeight.a` 按普通床、显式泉眼、固壁、排水口分类。共享判定见 `water_domain.glsl`。逐格局部 Patch 贴格边收口，固壁零通量，深坑和虚空限流单向排水。湿润度禁止跨墙。Legacy 网格和片元均裁掉虚空。
- 不透明阶段保留延迟贴花和地形凹槽。SSR / SSGI 共用合成前快照。水面需要 HDR 时取合成后的场景色，只有水面 SSR 需要其 Mip。四点折射逐个校验线性视深，失败回退原像素。维持真实光程吸收、F0 0.02、无 RGB 色散和低置信度 SSR 回退。LTC 使用 SWE 法线与 0.18 粗糙度。波纹相位来自 `Environment::AnimationTime()`。
- 主视图按水面（深度测试开启，禁止写深度）→ `DrawGroundHints`（共鸣、治疗及后续格阵提示）→ 传送门表面 → WBOIT 与战斗特效 → 天气粒子绘制。门内前向视图独立保留共鸣。传送门写深度后使旧快照失效，透明和后处理按需共享新深度。
- `WaterFluidSim` 的湿润度计算在冲量结束后复用 SSBO 3。停供后用持久一致映射和单个栅栏异步报告水深与湿润度，零超时轮询。暂停不消费报告，重建、重开和恢复供水丢弃旧报告。干涸清空双缓冲状态和通量，停绘并撤销 TAA 水体标记，湿润度独立蒸发至零。生产路径禁止同步读回。
- `GpuTimer` 分开记录 FluidSim 和 Water（含专用快照），跳过的阶段记零。按帧相加再统计百分位。RTX 5060 Laptop GPU 验收用「畸症」原生 1.00，60 帧预热、180 帧采样，1280×720 MDI 与 2560×1494 常规水体合计 P50 分别不超过 1.50 和 2.50 ms。复测干场景、退潮再涨潮、浮板、塔底、冰壳、粒子、五种氛围、隔离风暴、切关重建、缩放恢复与 Legacy 虚空。暂停全客户区差值最大值和均值均须为零。夹具、图像与 CSV 留在 `build/water23-window/`。
