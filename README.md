# 3D Tower Defense

四人小组的计算机图形学期末项目：使用 C++17 和 OpenGL 4.5 Core 制作 3D 塔防游戏。
项目协作约定和待决定事项见 [AGENTS.md](AGENTS.md)。

当前版本完成 **Phase 2–10 两波试玩（双关卡：经典试验场 / F2 灰蕈旧水坝）**及 **Step 1–19 渲染管线与基准体系**。在 16×8 立体关卡中按朝向部署五种塔，利用箱子、浮板、推拉、配对传送门、功能地板和五种动态环境守住基地。

- [Windows 启动与构建](#双击运行windows) · [操作与玩法](#两波试玩) · [渲染调试台](#渲染调试step-1) · [测试](#测试)
- 最新渲染功能见 [Step 13A–19](#自然湿润地形step-13a)。下方较早阶段的章节保留各阶段实现说明，当前默认设置以 F1 预设为准。

## 提交与分支规则

所有改动都走 **功能分支 → Pull Request → `main`**，不直接往 `main` 提交，也不对共享分支强推。

### 最快流程

```powershell
# 1. 从最新 main 开分支
git switch main
git pull --ff-only
git switch -c feature/enemy-animation

# 2. 改代码、编译、测试
cmake --build --preset windows-ninja-debug
ctest --test-dir build/windows-ninja-debug --output-on-failure

# 3. 提交并推送
git status
git add <明确的文件>
git commit -m "敌人：接入蒙皮动画"
git push -u origin feature/enemy-animation

# 4. 在 GitHub 开 PR，合并后收尾
git switch main
git pull --ff-only
git branch -d feature/enemy-animation
```

### 分支命名

- 只用英文小写字母、数字、`-`、`/`；
- 不用中文、空格、问号、表情；
- 一个分支只做一个功能；
- 合并后的分支不要继续用来做新功能，从最新 `main` 重新开。

示例：

```text
feature/enemy-animation
feature/phase10-ui
fix/camera-picking
docs/readme
```

### 提交前检查

- 代码能编译；
- 相关测试通过：

  ```powershell
  ctest --test-dir build/windows-ninja-debug --output-on-failure
  ```

- `git status` 里没有 `build/`、`.tools/`、`CMakeUserPresets.json`、`imgui.ini`、`*.blend1`；
- 没有密钥、个人绝对路径、无许可素材；
- `git diff` 看过实际改动，`git add` 只加需要的文件；
- commit message 说明“改了什么、为什么”。

### 推送与合并

- 推送自己的功能分支：

  ```powershell
  git push -u origin feature/enemy-animation
  ```

- 在 GitHub 开 PR，目标分支选 `main`；
- 至少一名组员 review；
- **不要对共享分支执行 `git push --force`**；
- PR 合并后删除远端分支（GitHub 的 **Delete branch** 按钮，或 `git push origin --delete <branch>`）；
- 本地切回 `main` 并快进，再删本地分支。

### main 有新提交时

如果你正在功能分支上开发，组员的 PR 已经合进 `main`：

```powershell
git fetch origin
git merge origin/main
```

解决冲突 → 重新编译 → 跑测试 → 提交 → 推送。不要直接对 `main` 强推。

### 不要提交的文件

- `build/`、`out/`、`vcpkg_installed/`
- `.tools/`（包括本机的 Blender、vcpkg 等工具）
- `CMakeUserPresets.json`
- `imgui.ini`、`*.blend1` / `*.blend2`
- 密钥、token、个人绝对路径
- 没有许可证的模型、贴图、音频

模型、贴图、音频等素材需要记录来源和许可证；能由脚本生成的资源（例如 `assets/models/monster.glb`）优先提交脚本 + 生成物，避免手改后无法复现。

### 常见错误

| 报错 | 含义 | 处理 |
|---|---|---|
| `couldn't find remote ref feature/xxx` | 远端没有这个分支，通常已合并删除 | 不要拉旧分支；`git switch main && git pull --ff-only` |
| `rejected ... non-fast-forward` | 远端有你本地没有的提交 | 先 `git fetch origin` + `git merge origin/main`，解决冲突后再 push |
| `Your branch is behind origin/main` | 本地 `main` 落后 | `git pull --ff-only` |
| `Your branch and origin/main have diverged` | 两边都有新提交 | merge 或 rebase，解决冲突后再 push |
| 分支名显示成 `？？？` | 终端编码把中文变成了问号 | 改用英文分支名；已合并的内容不受影响 |

## 两波试玩

按空格或 Enter 开始第一波。第一波 12 名敌人清完后有 8 秒建造间歇，届时自动开第二波，也可按 Enter 提前开波。第二波有 18 名敌人，加入快速和护甲型。空格可冻结战斗或间歇倒计时，按 R 随时重新开局。顶部状态条显示基地生命、波次、击杀和环境。

高台扇形塔命中时会伤及旁边敌人，冰霜塔会降低目标移速。各塔使用固定数值。撤退按原部署费的 50% 向下取整，波次和间歇期间每秒回复 1 费。

| 操作 | 效果 |
|---|---|
| 左键卡牌 → 格子 → 朝向 | 部署塔。箱子和浮板只需选格 |
| 左键已部署单位 / X 或 Delete | 查看单位 / 撤退已选单位 |
| WASD / Q、E 或滚轮 | 平移 / 缩放 |
| 右键或中键拖动 / F | 旋转 / 回全景 |
| 空格 / Enter / R / T | 开波或暂停继续 / 开波 / 重开 / 切换倍速 |
| 0 / 1 / 2 / 3 / 4 / 5 / 6 | 自动环境 / 常态 / 涨潮 / 退潮 / 黑暗 / 低温 / 源石风暴 |
| V / F2 / F8 / F9 / F1 | 路线与风场 / 切换关卡 / 节拍彩蛋 / 一键电影巡游 / 中文渲染调试台 |

测试通关路线可先按 1 固定常态，在第 2 列、第 5 行放朝南的推力塔，利用入口旁的坑。开波后攒费，先在第 2 列、第 8 行放朝北的拉力塔，再在第 3 列、第 5 行放朝南的扇形塔，在第 4 列、第 5 行放朝南的直线塔，在第 6 列、第 6 行和第 13 列、第 6 行放朝西的直线塔。坐标从 1 开始计数。

生成顺序、敌人属性和波次间隔见 `WaveManager.h`，塔的数值见 `TowerPattern.h`。Windows PR 工作流会编译、执行 CTest，并确认发布目录包含双方怪物模型和节拍音轨。

## 渲染调试（Step 1）

按 **F1** 打开或收起中文渲染调试台。默认 **高画质性能 (High)** 使用自动渲染缩放，**极致画质 (Showcase Ultra)** 使用原生分辨率。两档均开启 HDR、瓦片延迟 PBR、CSM/PCSS、Hi-Z 遮挡剔除与平滑置信度 SSR、自然湿润地形、六方向各向异性 VXGI、3D 体积云与云影、LTC 面光源、GPU 战斗 VFX / WBOIT / 折射冰壳、TAA 反应遮罩与揭露剔除，以及水体、体积雾和后处理。**传统兼容 (Legacy)** 提供基线对照，**Forward PBR** 也可在面板里独立选择。

暂停并固定机位后切换某项效果，可以直接对比画面和 GPU 耗时。缓冲预览提供线性 HDR 颜色与线性视距。**复制性能数据 (CSV)** 导出一条异步 GPU 时间戳样本，表头使用 ASCII，GPU 总耗时不含交换缓冲与垂直同步等待。

HDR 颜色和深度分别使用 RGBA16F 与 DEPTH_COMPONENT24。HDR 路径把呈现后的颜色和对应深度写到线性 RGBA8 合成目标。直出对照直接绘制到该合成目标，跳过 HDR 和曝光处理。世界空间提示继续对场景深度测试，然后两种模式共用一次着色器 sRGB 编码输出到窗口，再绘制 2D HUD 和 ImGui。

## 方向光阴影（Step 2A）

打开 **F1**，展开 **Shadows (Step 2B)** 并选择 **Single (2A)**。方向光固定使用一张覆盖整张地图的 2048×2048 深度贴图。改变相机视角不会改变光照覆盖范围。暂停后拉近塔或石柱，可直接比较 Hard、PCF 3x3 和 PCF 5x5。PCF Radius 以纹素为单位控制采样覆盖的半径。Bias 和 Slope Bias 调得过小会出现自遮挡纹，调得过大则会让接触处的影子脱离。额外的逐采样接收面深度修正能减轻地面条纹。调整方位角或俯仰角时可查看 Shadow Depth Map，GPU timing 会单独列出 ShadowPass。

## 级联阴影与 PCSS（Step 2B）

按 **F1** 展开 **Shadows (Step 2B)**。默认使用 CSM，四层各为 2048×2048，阴影距离为 40，Lambda 为 0.6。切换 **Single (2A)** 可在相同机位比较原有单张贴图；两个模式均支持 Hard、PCF 3×3、PCF 5×5 和 PCSS。

- **Cascades** 可查看或调整分割、稳定化、混合与分级染色。稳定化使用子视锥包围球和光空间纹素对齐。每级都保留整张地图的投射体深度范围，交界带取前一级末尾区间的 10%。PCF 的宽度在 CSM 中以世界单位设置。
- **Light & Filter** 可调整太阳方向和滤波。PCSS 先搜索遮挡物，再用遮挡物到接收面的世界空间光向距离乘以 **Light Size**，估算半影半径。**Max Filter Radius** 限制搜索和滤波范围。将太阳俯仰调低，对着石柱比较 PCF 5×5 与 PCSS，可观察接触处和远端软硬的差异。
- **Depth Preview** 可切换四宫格和单层深度。全景下近层可能为空，拉近后可看它覆盖地面。**ShadowPass** 统计单层或四层的深度绘制总耗时，滤波开销计入 **Opaque**。

## 前向 PBR、IBL 与材质调试（Step 3）

游戏默认以 **高画质性能 (High)**（即 **Deferred PBR**）启动。按 **F1**，在 **延迟渲染与动态光源 (Step 4)** 的 **渲染路径** 可随时切到 **Legacy**、**Forward PBR** 或 **Deferred PBR**，并展开 **PBR 与环境光 IBL (Step 3)** 调整材质和环境光。使用 Forward PBR 时建议保持开启 **离屏 HDR 渲染** 与 **ACES Filmic**（`Exposure = 1.0`）。

- **Show PBR Calibration Spheres** 打开独立的 5×5 球阵。粗糙度从左到右递增，金属度从下到上递增。切换 **IBL Diffuse** 与 **IBL Specular** 可观察漫反射补光和镜面环境反射。
- **Debug View** 可逐项检查材质。地形与石柱使用程序生成的法线和粗糙度贴图。glTF 的 Base Color 与 Emissive 贴图以 sRGB 上传，其余贴图以线性格式上传。材质视图以固定曝光呈现。
- 启动时生成环境立方体贴图、漫反射辐照度图、五级镜面预滤波图和 BRDF LUT。要使用有授权的等距柱状 Radiance HDR，启动前将绝对路径写入环境变量 `TD_HDR_ENV`。缺少文件或解码失败时使用程序化天空。调试面板显示当前来源和 GPU 预计算耗时。
- 阴影仅衰减太阳直射光。五种环境平滑调整太阳、天空和 IBL 色调，调试面板可继续切换 Single、CSM、PCF 和 PCSS。

## 延迟渲染与动态光源（Step 4A）

在 **F1 → Deferred & Lights (Step 4) → Render Path** 切换 **Legacy**、**Forward PBR** 或 **Deferred PBR**。两条 PBR 路径共用太阳阴影、IBL、动态光源和材质着色。延迟模式使用 HDR，保留原有 Present、3D 覆盖物以及 HUD 的绘制顺序。

- Geometry Pass 将线性底色/AO、世界法线/粗糙度、自发光/金属度写入三张纹理。光照使用硬件深度逆投影还原世界坐标。光照帧缓冲仅挂 HDR 颜色，等深度采样解绑后才将深度复制给天空盒、水面、冰壳和覆盖物。
- 黑暗模式的入口灯、按部署方向的塔灯、投射物和最多 24 盏共鸣点光源均从只读游戏状态生成。共鸣格的发光纹路独立于点光源开关。塔灯强度和曝光属于渲染设置，部署规则仍使用原有环境判定。
- **G-Buffer View** 全屏检视七种通道，HUD 保持可见。**GPU timing** 的 **Copy CSV** 复制一条已完成的异步 GPU 样本，耗时单位为毫秒。

## 瓦片延迟着色（Step 4B）

选择 **Deferred PBR** 后，用 **Deferred Mode** 在 **Fullscreen (4A)** 和 **Tiled Compute (4B)** 间切换。Compute 工作组对应 16×16 个像素。它先排除天空并归约硬件深度，再对反投影所得的观察空间包围盒做光源球体相交测试。聚光灯也按完整影响球测试，以保留圆锥边缘。

每瓦片最多存 128 个光源索引，按原始光源顺序累加。超限的瓦片回退到全光源遍历。开启 **Show Tile Light Heatmap** 可查看候选光源数量，冷蓝表示零，暖色表示高密度，亮品红表示达到列表容量。**Heatmap Opacity** 调整叠加透明度。关闭热力图后，暂停并固定机位，通过 **Extra Stress Lights** 设置 0、32、96、256，可用 **Copy CSV** 对比三条路径的 GPU 耗时。

## HDR Bloom 与 SSAO（Step 5A）

在 **F1 → 后处理与环境光遮蔽 (SSAO)** 分别调整两项效果。High 和 Ultra 默认开启 Bloom 与 SSAO。

- **Bloom** 支持 HDR 下的 Forward PBR 和两条 Deferred 路径。建议使用 **ACES Filmic**。Threshold 和 Soft Knee 控制哪些亮部进入六级 HDR 链，Filter Radius 控制每级升采样的扩散距离。亮部先经过 13-tap 降采样和首级 Karis 加权，再经过 9-tap Tent 升采样。合成在曝光与色调映射前，覆盖物和 HUD 随后绘制。用 **View Bloom Only** 观察光晕。
- **SSAO** 在延迟路径以半分辨率取 24 个半球样本。Radius 控制采样范围，Bias 减少表面自遮蔽，Power 调整暗部深度。双边滤波使用深度与法线保边，合成时再按深度上采样。**View SSAO Only** 可切换原始与滤波检视，Final Lit 中只有 IBL 环境光受 AO 调制。
- **GPU timing** 与 **Copy CSV** 分别报告 SSAO（采样加双边滤波）和 Bloom（降采样加升采样）。

## 深度感知潮汐水体与 GPU 风场粒子（Step 5B）

在 **F1 → Water & GPU Particles (Step 5B)** 中分别调整水体与天气粒子：

- **Water**：支持在 **Legacy**、**Depth Shader (5B)** 与 **Shallow Water + Tess (8A)** 间实时切换。Depth Shader 在绘制水面之前先将不透明深度拷贝到只读纹理（避免 FBO 读写反馈环），基于场景深度重建水下厚度，实现 Beer-Lambert 深度吸光、双层滚动波纹法线、Fresnel 镜面反射与岸边白沫，并支持 **View Water Depth** 深度调试视图。
- **GPU Particles**：支持 **CPU Legacy** 与 **GPU Compute** 实时切换。GPU 路径通过 `weather_particles.comp`（Compute Shader + SSBO）以零 CPU 回读方式驱动 `1,000`–`65,536` 颗粒子，在低温与源石风暴中复用 `Environment::WindAt` 风场推进并支持 HDR 自发光（接入 Bloom）。**GPU timing** 与 **Copy CSV** 单独汇报 `Water`、`Particle Compute` 与 `Particle Draw` 耗时。

## FXAA、分级 CSM 优化、Render Scale 与画质预设（Step 6A）

- **一键画质预设**：在 **F1** 顶部预设栏提供 **Legacy**、**High (Performance)** 与 **Showcase Ultra**（修改任一子项自动标记为 **Custom**）。`High (Performance)` 启用 1024 分级 CSM（仅近层跑 PCSS，远层降级轻量 PCF）、16 采样 SSAO 与自动 **Render Scale**，兼顾 2.5K/4K 高分屏帧率与画质；`Showcase Ultra` 以原生分辨率全开 2048 全级 PCSS 与高采样特效。
- **统一渲染缩放（Render Scale）**：所有 3D 离屏目标（G-Buffer、Tile Culling、SSAO、SSR、Water、Bloom、FXAA 及 3D 覆盖物）统一在缩放后的 `(renderW, renderH)` 下完成，最终由硬件 `GL_LINEAR` 放大到原生窗口尺寸后再绘制 2D HUD 与 ImGui，确保高分屏卡牌与文字始终锐利，且鼠标射线拾取不受影响。
- **FXAA 3.11**：在 **F1 → Anti-Aliasing (Step 6A)** 控制，运行于已完成 Tone Mapping 与 sRGB 编码的 LDR 图像上，位于 2D HUD 和 ImGui 之前，提供 **Show FXAA Edges** 边缘检视与阈值/子像素混合参数。

## 静态低模 PBR glTF 资产与双显卡自动识别（Step 6B）

- **双显卡自动请求**：`src/main.cpp` 在 Windows 下导出 `NvOptimusEnablement` 与 `AmdPowerXpressRequestHighPerformance`，启动时自动请求高性能独立显卡，并在 **F1** 面板与 **Copy CSV** 中输出当前 `GL_RENDERER`。
- **可复现静态 PBR 资产**：由 [`tools/blender/make_static_assets.py`](tools/blender/make_static_assets.py) 无界面生成 8 个风格统一的 `.glb` 模型（`tower_linear.glb`、`tower_fan.glb`、`tower_pusher.glb`、`tower_puller.glb`、`pillar.glb`、`route_box.glb`、`rubble.glb`、`float_pad.glb`），运行时继续完全复用 `cgltf`（不引入 Assimp），通过 `StaticModel` / `StaticMesh` 上传 PBR 材质并在 **F1** 中提供 **使用静态 glTF 模型** 一键对照原有几何方块（已在 Step 12B 升级为倒角硬表面几何 + 内嵌 `256×256` PBR 贴图）。

## 屏幕空间反射（SSR）与深海水色调校（Step 7A）

在 **F1 → Screen-Space Reflections (Step 7A)** 中调整反射开关与步进参数：

- 在水体与高金属/低粗糙度不透明表面（塔身金属件、PBR 校准球阵）之前拷贝只读 `SceneColorCopy`（含 5 级 Mipmap）与 `SceneDepthCopy`，彻底杜绝反馈环。
- `assets/shaders/ssr.glsl` 采用观察空间“近密远疏”几何递增步进（Exponential Step Size）、每像素 IGN 抖动、距离自适应厚度校验、6 步二分精化及前景遮挡衰减，同时服务于不透明表面与潮汐水面，支持 **View SSR Only** 纯反射调试。
- 潮汐水体在线性 HDR 空间调校为沉郁深海风格，**Water** 面板提供 **Shallow / Deep Color** 实时调色盘与 **Depth Absorption**、**Reflection Strength**、**Foam Brightness** 控制。

## 半分辨率体积聚光灯（Step 7B）

在 **F1 → Volumetric Spot Lights (Step 7B)** 中调整散射密度、各向异性（Henyey-Greenstein 相函数）、3D 流动尘埃噪点、步进数与最大追踪距离：

- 以半分辨率离屏缓冲对 SSBO 聚光灯（已部署塔灯）与黑暗入口灯进行深度截断光线步进（配 IGN 抖动消除层纹），再经可分离深度保边双边滤波与双边上采样叠加回线性 HDR 场景，不穿过实心高台/石柱，且不污染 2D HUD 与 ImGui。
- 常态（`1`）与涨潮（`2`）默认关闭环境体积雾以保持画面通透，体积光束专注服务于 **Darkness（`4`）** 与 **OriginiumStorm（`6`）**，支持 **View Volumetric Only** 独立检视。

## 浅水流体模拟（SWE）与硬件曲面细分波浪（Step 8A）

在 **F1 → Water & GPU Particles (Step 5B) → Water** 中将 **Water Mode** 设为 **Shallow Water + Tess (8A)**（`High` 与 `Showcase Ultra` 默认启用）：

- **Virtual Pipe SWE（Compute Shader）**：`WaterFluidSim` 维护 `256×128` `GL_RGBA32F` 地形与掩码图（`R=纯地面底床高度`、`G=石柱/阻路箱障碍掩码`、`B=深坑内部排水掩码`，放/收箱子或石柱倒塌自动刷新）与 ping-pong `GL_RGBA32F` 水深/流速/白沫图，通过 `swe_flux.comp` 与 `swe_integrate.comp` 每帧 6 子步积分，含 Mei et al. 非负缩放保护、风场推力耦合、涉水敌人/石柱/弹道脉冲涟漪 SSBO、深坑指数瀑布排水与边界渐进涌潮；`Space` 暂停时完全冻结。
- **OpenGL 4.5 硬件曲面细分（TCS/TES）**：`water_tess.vert` / `water.tesc` / `water.tese` 基于 `32×16` `GL_PATCHES` 四边形网格按共享边距离动态调整细分等级（`2..16`，零裂缝），并对高台干边界顶点做精确 `texelFetch` 水平压平与贴墙守卫，杜绝水面爬墙拉帐篷；开启 **Wireframe** 可直观观察动态细分 LOD。
- **光学与细节打磨**：采用 Valve 双相位周期流场（Two-Phase Flow Advection）驱动平滑解析波浪法线、柔和动态水底焦散与高频蕾丝白沫，彻底消除长时间 UV 拉伸；接入视角倾角增强的对称波纹水底折射与水下深度防穿帮守卫；地图地块几何改为无缝 `1.00 × 1.00` 并辅以片元平贴砖缝线，消除砖缝深度断层。面板提供 **Enable High-Ground Spring**、**View Fluid State**（水深/速度场/白沫）、**Visual Water Height Scale**、**Refraction Strength**、**Caustics Intensity** 与独立 **Fluid Sim** GPU 计时。

## 聚光灯阴影图集与散景景深（Step 8B）

在 **F1 → 聚光灯阴影与散景景深 (Step 8B)** 调整两项效果：

- **Spot Shadow Atlas（`2048×2048` 4×4）**：`SpotShadowAtlas` 为最多 16 盏活跃聚光灯分配独立 `512×512` 深度槽位（含半纹素内缩防止邻格串色），在 `SpotShadowPass` 中同时绘制静态场景与蒙皮动画敌人（无活跃聚光灯时自动跳过，耗时 `0.000 ms`）。直接光照（`scene_lighting.glsl`）采用槽位内 4-tap PCF 投影，体积光与 Froxel 3D 体积雾采用深度比较，让石柱、高台与走过光束的怪物在雾气中切出随动作移动的立体黑色阴影通道。面板提供 **启用聚光灯阴影**、**体积光阴影穿透**、偏置参数、活跃槽位计数与 `4×4` 阴影图集实时缩略图。
- **聚焦联动移轴散景景深（Bokeh DoF）**：`DofPass` 运行于线性 HDR 空间（`VolumetricPass` 之后、`TaaPass` / `BloomPass` 之前），采用 Vogel Disk 黄金角螺旋采集与前景防渗漏权重，3D 覆盖物、2D HUD 与 ImGui 保持 100% 锐利。默认 **点塔自动聚焦 (Auto Focus)** 与 `Camera` 点塔聚焦状态平滑联动（全景清晰，点塔拉近自动虚化前景与背景，按 `F` 回全景平滑恢复）；另支持 **移轴全景 (Tilt-Shift)**、**手动对焦 (Manual)** 与 **仅查看散景圆 (View CoC)**（绿 = 合焦，红 = 近景虚化，蓝 = 远景虚化）。`High` 与 `Showcase Ultra` 分别使用 16 和 28 采样。
- **GPU timing** 与 **Copy CSV** 新增独立 `SpotShadow` 与 `Bokeh DoF` 耗时列。

## 屏幕空间全局光照、视差遮蔽贴图与中文调试台（Step 9A）

按 **F1** 打开的渲染调试面板已全量中文化（加载 Windows 中文字体），并在 **SSGI 全局光照与视差贴图 POM (Step 9A)** 中提供以下控制：

- **SSGI（屏幕空间全局光照）**：半分辨率 HDR 射线追踪 + 双边保边降噪，让高台、石柱、地板与亮部之间产生柔和的间接漫反射溢色（Color Bleeding）。High 预设使用 `4 rays × 12 steps`，Showcase Ultra 使用 `8 rays × 16 steps`，可勾选 **仅查看 SSGI** 单独检视间接光。
- **POM（视差遮蔽贴图）**：在延迟几何阶段对地形砖面执行切线空间多层射线步进（High `8–12` 层，Ultra `12–20` 层）与自阴影，增强地砖接缝与石面的真实立体凹凸感。

## 时间抗锯齿与运动矢量缓冲（Step 9B）

在 **F1 → 抗锯齿与渲染比例 (FXAA / TAA)** 中支持三种抗锯齿模式实时切换：**关闭 (Off)**、**FXAA**、**时间抗锯齿 (TAA)**。**高画质性能 (High)** 与 **极致画质 (Showcase Ultra)** 默认开启 **TAA**，**Legacy** 默认关闭。

- **Halton (2, 3) 亚像素抖动隔离**：16 帧周期亚像素抖动仅作用于开启 TAA 时的主场景绘制；鼠标格子拾取、阴影贴图、速度计算、3D 覆盖物与 2D HUD/ImGui 严格使用未抖动投影矩阵；`Space` 暂停且相机静止时自动冻结抖动序号。
- **G-Buffer `RT3` 运动矢量（静态 + 蒙皮骨骼速度）**：新增 `GL_RG16F` 速度缓冲，静态与动态刚体通过未抖动 `uPrevModel` 计算速度，红/黄蒙皮怪物通过按 `enemy.id` 缓存的 `uPrevJoints[64]` 计算逐顶点骨骼速度，静止地面速度严格归零。勾选 **仅查看运动矢量 (View Velocity)** 可实时可视化速度场。
- **TAA Resolve（线性 HDR）**：在 `DofPass` 之后、`MotionBlurPass` / `BloomPass` 之前执行，采用 3×3 最近深度速度扩张、Catmull-Rom 5-tap 历史采样、YCoCg 3×3 方差裁剪（防拖尾鬼影）、Karis/Reinhard 亮度加权融合与限幅 CAS 轻度锐化。切换抗锯齿模式、缩放/最小化恢复窗口或按 `R` 重开时自动安全重置历史缓冲。

## 电影级后处理链与软粒子（Step 10A）

在 **F1 → 电影级后处理与软粒子 (Step 10A)** 中统一调控：

- **McGuire (2012) 逐物体与相机动态模糊 (`MotionBlurPass`)**：紧接在 `TaaPass` 之后的线性 HDR 空间执行，复用 `RT3` 运动矢量与 `SceneDepthCopy`，采用 `Tile-Max (16×16) → Neighbor-Max (3×3) → 深度加权收集` 经典三步法，避免前景物体拖尾污染背景，并支持 **仅查看瓦片速度** 调试。
- **Compute 256-bin 对数亮度直方图自动曝光 (`AutoExposurePass`)**：两段 Compute Shader（`luminance_histogram.comp` + `luminance_adapt.comp`）按人眼明暗自适应曲线平滑调节曝光，暂停时冻结适应。
- **程序化 3D LUT 电影调色与暗角**：为 5 种动态环境（常态、潮汐、黑暗、低温、源石风暴）分别生成 `32³` 3D LUT 并在环境切换时平滑插值混合，严格在 2D HUD 与 3D 部署提示格之前完成色调映射。
- **深度软粒子（Soft Particles）**：GPU 天气粒子读取场景线性深度平滑淡出地面/建筑交界硬穿插。

## 屏幕空间接触阴影与延迟贴花（Step 10B）

- **屏幕空间接触阴影（Contact Shadows）**：在延迟光照阶段沿太阳方向执行短距屏幕空间光线步进，消除近景聚焦下怪物脚底、塔底座与石柱底部的阴影脱离（Peter-Panning），可勾选 **仅查看接触阴影** 单独检查。
- **G-Buffer 延迟贴花（Deferred Decals）**：使用独立深度拷贝 `CopyGBufferDepth()`（零 FBO 读写反馈环），以 3D OBB 投影将共鸣裂纹、低温霜痕与战斗焦痕/石柱砸痕直接混合写入 G-Buffer（`RT0 / RT1 / RT2`），无缝享受后续阴影、SSAO、SSR 与 Bloom，支持 **显示贴花包围盒** 调试。

## Hillaire (2020) 实时物理大气散射与动态 IBL（Step 11A）

在 **F1 → 物理大气散射与天空 (Step 11A)** 可实时切换 **传统天空 / HDRI** 与 **Hillaire (2020) 物理大气**：

- 基于 Compute Shader 实时计算三张 `GL_RGBA16F` 物理大气查找表：`Transmittance LUT (256×64)`、`Multi-Scattering LUT (32×32)` 与 `Sky-View LUT (192×108)`，融合 Rayleigh 瑞利散射、Mie 米氏散射与 25 km 臭氧吸收。
- 太阳仰角/方位角变化时实时更新太阳透射率色温，并可联动触发动态 IBL 立方体贴图重烘焙（`ibl_skyview.frag`），与五种环境无缝过渡。

## Froxel 3D 视锥体素体积雾（Step 11B）

在 **F1 → 体积雾与聚光灯阴影** 中支持实时切换 **关闭 / 屏幕空间光束 (7B) / Froxel 3D 体积雾 (11B)**：

- 使用三张 `160×90×64` 的 `GL_RGBA16F` 3D 纹理（双缓冲乒乓注入 + 时域重投影融合 + 前向深度切片积分），在三维视锥体素内统一计算太阳 CSM 丁达尔光束、塔灯聚光阴影通道与低温/黑暗/源石风暴环境雾。
- 常态与涨潮保持画面通透，黑暗与源石风暴下立体光束与阴影通道显著增强，同时较屏幕空间 7B 路径在 Ultra 黑暗场景实现 **16.5×** 的 Pass 级加速。

## GPU-Driven 间接绘制与硬表面 PBR 贴图资产（Step 12A / 12B）

在 **F1 → GPU 驱动渲染 (Step 12A/B)** 中支持 **传统逐物体提交 (CPU)** 与 **GPU 驱动间接绘制 (MDI)** 实时切换，并内置 `0–2048` 外围静态实例压测滑块与 **冻结剔除视锥** 调试：

- **100% 纯 OpenGL 4.5 Core AZDO 架构**：`GpuDrivenRenderer` 将全部 8 个静态 `.glb` 资产合并为单一 Mega-Buffer（单 VAO/VBO/EBO），经 Compute Shader 执行 6 平面 Gribb-Hartmann 视锥剔除并紧凑写入可见实例索引（通过 `divisor = 1` 顶点属性替代 GLSL 460 `gl_BaseInstance`），主几何与阴影阶段均以 **1 次 `glMultiDrawElementsIndirect`** 完成绘制。
- **8 个升级版硬表面 PBR `.glb` 资产 + `GL_TEXTURE_2D_ARRAY` 贴图管线**：[`tools/blender/make_static_assets.py`](tools/blender/make_static_assets.py) 支持 Blender 4.5 无界面与纯 Python 标准库零依赖双模式，程序化生成倒角硬表面几何与严格 `256×256` 内嵌 PBR PNG（`BaseColor` 不透明 sRGB、`Normal` 切线空间法线、`MetallicRoughness` 线性 `G=粗糙度 / B=金属度`、`Emissive` 等离子电路自发光，含 `TANGENT.w` 手性且严格接地 `|minY| < 1e-3`）。
- CPU 路径（`StaticModel` / `StaticMesh`）与 MDI 路径（64 字节 `std430` `MaterialSSBO` + 4 张 9 级 Mipmap 的 `256×256` `GL_TEXTURE_2D_ARRAY`）采用完全一致的 TBN 法线解包与 PBR 着色公式。在 RTX 5060 2.5K Release 2,048 带贴图实例压测下，MDI 将静态 Draw Call 从 **6,160 降至 1**，High 预设帧率由 **53.9 → 179.2 FPS（3.32×）**，Ultra 原生 2.5K 帧率由 **42.0 → 96.2 FPS（2.29×）**。

重新生成 8 个静态 PBR `.glb` 资产或运行 8 组合 2.5K 性能基准：

```powershell
python tools/blender/make_static_assets.py -- assets/models
```

```cmd
set "TD_STEP12B_BENCH=%CD%\profile-step12b.csv"
build\windows-ninja-release\tower_defense.exe
set "TD_STEP12B_BENCH="
```

## 自然湿润地形（Step 13A）

四层 `256×256` 程序化 PBR 材质使用 Height-Lerp 混合。当前色板涵盖暖灰褐石板、细砂土、哑光清水混凝土和深色板岩，保留浅格缝和功能格标识。低频世界空间色调变化打散重复纹样。SWE 湿润图控制退潮后地面的压暗、粗糙度与法线平滑，湿区可继续接收 SSR。在 **F1 → 地形材质与潮汐湿润** 检查湿区。

## Hi-Z 深度金字塔（Step 13B）

- **GPU 驱动渲染与 Hi-Z 遮挡剔除** 提供传统 CPU 与 GPU MDI 对照、冻结剔除视锥、0–2048 外围实例和 Hi-Z Mip 预览。三帧统计环异步回读计数。
- `GL_RG32F` 金字塔同时归约 Min 与 Max 深度。两遍遮挡剔除用上一帧 Max 拒绝候选，以本帧深度当帧重测补画。级联阴影和聚光灯阴影仍使用全量投射体。
- **屏幕空间反射 (SSR)** 提供 7A 指数步进与 13B Hi-Z 层次追踪对照。层次追踪使用当前帧 Min 深度，也用于湿石板和水面。

## 世界空间全局光照（Step 14A）

在 **F1 → 全局光照 (SSGI / VXGI)** 切换 **关闭 / 屏幕空间 SSGI / 世界空间 VXGI**。VXGI 将地形、功能格和物件代理注入 `128×32×64` 辐射体素，生成六级 Mip，再以六根漫反射锥和可选镜面锥追踪。将发光塔移出画面时，VXGI 仍能从体素取到间接光。面板可查看单独的间接光以及不同 Y 高度、Mip 的体素切片。

Step 16B 在共享 Mip 0 上新增六张方向性 Mip 链。High 和 Showcase Ultra 默认启用六方向过滤，面板可切回 Step 14A 的各向同性过滤，或选择任一方向预览。六方向链额外占用约 1.71 MiB。使用 `TD_INIT_PRESET=step16b_thin_wall` 或 `step16b_offscreen` 可打开只读渲染的薄墙对照场景。

## 体积云与动态云影（Step 14B）

启动时用 Compute Shader 生成可平铺 Perlin-Worley 3D 云形与细节噪声。物理天空的体积云采用半分辨率 `4×4` Bayer 分帧和历史重投影。五种环境各有不同云层参数，云随游戏风场漂移并随暂停冻结。**F1 → 3D 体积云与动态云影** 可调整覆盖率、密度与银边，或单独检视 `256×256` 云影图。云影作用于 PBR 直射光、水体、Froxel 和 VXGI 的太阳项。

## LTC 面光源与石柱、浮板换肤（Step 14C）

在 **F1 → 多边形面光源 (LTC)** 开启演示大光板与 PBR 校准球阵。球阵从左到右的粗糙度为 `0.05–1.0`，可看到锐利矩形高光逐步展宽。塔身能源板、活跃共鸣格、入口与终点信标共用最多 32 盏矩形面光源。面板支持双面发光、仅查看 LTC 和水面反射对照。GPU 耗时计入延迟光照或前向绘制与水面阶段。

两张 LTC 查找表来自 [Heitz 等人的参考实现](https://github.com/selfshadow/ltc_code/tree/31e5e96b54f98f33098f8503003119ba2231a1c6)，以原始半浮点数据内嵌，见 [LTC 许可证与论文引用](assets/LTC-LICENSE.txt)。石柱与浮板采用低对比哑光材质，可用原生成脚本单独重建：

```powershell
python tools/blender/make_static_assets.py assets/models pillar.glb float_pad.glb
```

## GPU 战斗特效、WBOIT、折射冰壳与电影运镜（Step 15）

在 **F1 → 战斗特效、折射冰壳与电影镜头 (VFX / WBOIT / F9 · Step 15)** 中调整以下功能（`High` 与 `Showcase Ultra` 默认全部开启，`Legacy` 默认关闭）：

- **GPU 战斗 VFX（`CombatVfxSystem`）**：纯渲染层观测战斗事件，不修改逻辑规则；使用 8,192 槽位 Compute 粒子池（`vfx_particles.comp`）与最多 256 条光束/冲击波/拖尾，覆盖五种防御塔射击、受击与石柱倒塌反馈，可调 **VFX 发光强度**。
- **WBOIT 顺序无关半透明**：使用 `GL_RGBA16F` Accum 与 `GL_R16F` Reveal 双目标（`wboit.glsl`、`wboit_composite.frag`），无需 CPU 排序即可正确混合多层叠加粒子、光束与冰壳；GPU 计时独立列出 `VfxCompute` 与 `Wboit`。
- **折射次表面冰壳**：低温冻结塔身外包裹带背景折射与 RGB 色散的冰晶外壳（`ice_shell.vert/.frag`），可调 **冰壳折射色散强度**。
- **一键电影巡游（F9）**：[`CinematicCamera`](src/CinematicCamera.h) 沿 4 段 Catmull-Rom 闭环轨执行 23 秒巡游（低空水面、天际线、建筑近景与战术全景），联动景深焦点，支持调速（`0.25x–2.50x`）与 **暂停时继续巡游**。预设入口支持 `TD_INIT_PRESET=step15_battle` 或 `step15_cinema`。

## TAA 反应遮罩、揭露剔除与 SSR 置信度平滑（Step 16A）

- **TAA 反应遮罩与遮挡揭露剔除**：在 **F1 → 抗锯齿与渲染比例 (FXAA / TAA)** 中控制。水体、战斗 VFX 与天气粒子写入 `GL_R8` `ReactiveMask`，同时 `TaaHistory` 缓存上一帧线性深度；[`taa.frag`](assets/shaders/taa.frag) 通过历史深度比对检测解遮挡（Disocclusion），动态降低历史权重并收紧 YCoCg 方差裁剪，抑制半透明拖影与镜头扫过遮挡物边缘的鬼影。支持调节 **反应遮罩权重**、**遮挡揭露抑制** 及 **仅查看 TAA 反应/揭露图**（红 = 反应 / 绿 = 揭露）。
- **SSR 置信度平滑**：在 **F1 → 屏幕空间反射 (SSR)** 中提供 **启用 SSR 置信度平滑**、**SSR 边缘/厚度柔化** 与 **仅查看 SSR 置信度**，采用五次平滑曲线（`SsrSmoother`）柔化厚度、屏幕边缘、前景与粗糙度过渡，同步服务于不透明表面与潮汐水面。

## 主题关卡「灰蕈旧水坝」与蘑菇材质体系（Step 18）

按 **`F2`** 或在 **F1** 面板顶部下拉菜单可在 **关卡 1：经典试验场**（默认启动，保持原版规则与 10/10 CTest 零改动）与 **关卡 2：灰蕈旧水坝 (Fungi Old Dam)** 间一键无痛切换，切关时自动重建 SWE 流体高度场、湿润度图、VXGI、贴花、VFX 与时域历史缓冲：

- **三套程序化 `256×256` PBR 蘑菇 `.glb` 资产**（[`tools/blender/make_fungi_assets.py`](tools/blender/make_fungi_assets.py)，支持 Blender 4.5 与纯 Python 零依赖双模式）：
  - **宽伞盖暖橙巨伞（`mushroom_glass.glb`）**：半径约 `0.86–0.91` 世界单位的饱满波浪伞棚 + 柔和奶油白浅斑 + 粗壮米白菌柄，严格非金属、粗糙度 `0.22–0.30`、**全部件零自发光（G-Buffer `RT2 = 0`）**，纯走不透明 PBR 与 CSM/PCSS 阴影，在地面投下大片深沉清晰的伞状实影。
  - **中型迷幻果冻菇（`mushroom_jelly.glb`）**：WBOIT 半透明软糯果冻伞盖与温和内发光核（`mushroom_jelly.frag`），呈现饱满宝石质感次表面透光。
  - **7 朵成簇 MDI 发光小蘑菇（`mushroom_cluster.glb`）**：接入 `GpuDrivenRenderer` 单次 MDI 间接绘制（42 处成簇小菇 + 8 棵中型果冻菇），混搭电光青、迷幻品红、荧光薄荷绿、珊瑚蜜桃、琥珀金、霓虹紫罗兰、冰海蓝 7 种迷幻配色，穿插点缀于巨伞投影下方、湿润河道边与薄坝隔墙西侧；发光强度、局部点光与 VXGI 溢光已压暗至夜色萤火级别，按 `4` 进入黑夜模式仍保持深邃氛围（共鸣地板同步调暗为神秘微荧光）。
- **F8 节拍同步彩蛋**：开启 `F8` 后，灰蕈旧水坝内全部大蘑菇（`0.75×` 厚重 Q 弹）与中小蘑菇（`1.05×` 活泼弹跳）围绕底面原点 `Y = 0` 同步压扁弹跳，并联动 `ShadowPass` / `SpotShadowPass` 与 `m_fungiPrevModels` 速度历史，保证阴影同步律动且 TAA / 动态模糊无鬼影。

## 真·门中门实时透视传送门、跨高度流场与三层大落差水坝（Step 19）

在 **F1 → 灰蕈旧水坝与传送门 (Step 18/19)** 中实时调试传送门与三层水坝：

- **三层大落差立体地形**：上游高坝（Tier 3，路格 `Y=+1.60` / 高台 `Y=+2.20` + 双泄洪口高落差瀑布）→ 中下游深河谷（Tier 1，河道 `Y=0.00` / 坝墩 `Y=+0.75` / 薄隔墙 `Y=+1.05` + 两口深渊泄水井与可击倒石柱）→ 东岸高台（Tier 2，路格 `Y=+0.90` / 高台 `Y=+1.50`）；同步扩展 VXGI 高度体素（`Y ∈ [-1.0, +3.4]`）、`ShadowMap` 包围盒与关卡 2 专属 `F9` 电影运镜。
- **配对传送门与跨高度流场寻路**：普通四邻接严格限制高差 `|hA - hB| <= 0.35`（杜绝爬悬崖）；从终点反推流场时加入有向传送边 `exitCell -> entryCell`（代价 `1`），原生支持箱子改道、防堵校验与 `V` 键跨层绿色流向箭头；传送门格禁建塔与箱子。敌人跨门瞬移递增 `teleportGeneration`，渲染层精准重置当帧 `prevModel / prevJoints` 杜绝 TAA 与动态模糊全屏拖尾，并在出入口触发折跃 VFX。
- **Valve 风格“真·门中门”实时透视（`PortalRenderer`）**：4 槽位 `GL_RGBA16F` 离屏虚拟相机（`V_portal = V_main * M_in_eff * R_180 * inv(M_out)`）配合 **Lengyel (2007) 斜近平面投影裁剪**，精确裁除目标门后方的实心高坝与混凝土墩遮挡；门面着色器（`portal_surface.frag`）使用未抖动裁剪坐标采样防 TAA 抖动并输出高 `ReactiveMask`。面板支持一键切换 **能量旋涡 (轻量) / 真·门中门实时透视**、实时开关 **启用斜近平面裁剪 (Oblique Clip)**、切换 `256/512` 门内分辨率及查看实时 ACES 预览缩略图；`GpuTimer` 新增独立 `PortalPass` 计时项（RTX 5060 2.5K 实测：4 扇 `512×512` 实时门全开时 **High `129.7 FPS` / Showcase Ultra `77.5 FPS`**，`PortalPass` 约 `1.89–2.00 ms`）。

重新生成 3 套蘑菇 `.glb` 资产：

```powershell
python tools/blender/make_fungi_assets.py -- assets/models
```

### 运行渲染基准

Release 构建支持下列环境变量。值为输出 CSV 路径，每次设置一项。程序运行预设场景、记录 GPU 时间戳并自动退出。窗口大小取决于本机最大化后的客户区，CSV 同时记录窗口和实际渲染分辨率。

| 环境变量 | 对照场景 |
|---|---|
| `TD_STEP13B_BENCH` | 俯视与低仰角、0/2048 外围实例、指数步进与 Hi-Z SSR |
| `TD_STEP14A_BENCH` | High 与 Ultra 的 SSGI / VXGI |
| `TD_STEP14B_BENCH` | High 与 Ultra 的正午、8° 日落、源石风暴 |
| `TD_STEP14C_BENCH` | High 与 Ultra 涨潮场景下的 LTC 开关 |
| `TD_STEP15_BENCH` | High 与 Ultra 战斗场景下的 VFX / WBOIT / 折射冰壳对照 |
| `TD_STEP16A_BENCH` | TAA 反应遮罩/揭露剔除与 SSR 置信度平滑开关对照（可配合 `TD_STEP16A_CAPTURE` 抓帧） |
| `TD_STEP16B_BENCH` | High 与 Ultra 的各向同性 / 六方向 VXGI |
| `TD_STEP18_BENCH` | High 与 Ultra 的「灰蕈旧水坝」2.5K 全管线基准 |
| `TD_STEP19_BENCH` | High 与 Ultra 的三层大落差「灰蕈旧水坝」+ 4 扇实时透视传送门 2.5K 基准（含 `PortalPass`） |

**Step 17 固定分辨率基准**使用 Release 版，运行 `python tools/benchmark_step17.py --exe build/windows-ninja-release/tower_defense.exe --out build/step17`。在 RTX 5060 的 `2560×1494` 最大化帧缓冲下，每组用独立进程以 `1/60 s` 固定步长回放，预热 60 帧后采样连续 180 帧。Legacy、High Fixed 和 Ultra Fixed 都锁定为原生分辨率，High Auto 单独使用 `1309×764`。请保持窗口尺寸，基准会检查每帧实际分辨率。

`profile-step17-scenes.csv` 与 `profile-step17-ablation.csv` 记录含插值的 P50/P95/P99，`raw/` 保存每帧数据、瓦片直方图和实窗日志。CPU 时间为游戏更新加 GL 提交的经过时间，显式 GPU 等待和交换缓冲单独计量。整帧时间包含这些开销，GL 驱动在提交内部的隐式阻塞仍计入提交时间。瓦片直方图单独回放，深瓦片按前景观察空间深度跨度大于 2 个世界单位定义。

```powershell
$env:TD_STEP14C_BENCH = Join-Path (Get-Location).Path 'build\profile-step14c.csv'
.\build\windows-ninja-release\tower_defense.exe
Remove-Item Env:TD_STEP14C_BENCH
```

## Phase 10 节拍动作彩蛋

- 按 **F8** 开关。开启时，已部署的塔、存活敌人以及「灰蕈旧水坝」中的全部大中小蘑菇（含同步阴影与门内视图）**随节拍垂直压扁/回弹**：重拍压扁约 45%、反拍拉高约 30%，脚底保持贴地，身体变矮变宽，再拉高变窄；不再横向摇摆或倾斜。选中角标和血条跟随模型，鼠标命中继续按原来的包围盒判定。关闭时音乐立即停止，模型在约 0.15 秒内恢复。
- 游戏自带获授权的《朋友的酒》DJ 版。构建会把音乐、节拍配置和其他运行资源复制到可执行文件旁的 `assets/`，下载后即可按 F8 播放。将可执行文件与旁边的 `assets/` 一起移动即可保留这些资源。
- 本机如需换曲，可在运行目录的 `assets/audio/` 放入 `pengyoudejiu.mp3` 或 `pengyoudejiu.wav` 及对应节拍配置。程序优先读取这些本机文件。所有音频都无法播放时，右上角显示静音预览。
- `assets/audio/party-beat.txt` 首行依次为 BPM 和重拍偏移秒数。后续可选行依次为曲内时间（秒）和该段的新偏移（秒）。当前配置为本地 DJ 版校准，换曲时可改首行并移除原曲的分段偏移。播放器每次循环都从头对拍。
- 空格暂停时会冻结音乐和律动，继续时从暂停点恢复。游戏倍速键 T 控制战斗速度，音乐维持原速。按 R 重置时关闭彩蛋。

## 怪物模型与蒙皮动画

敌人使用带骨骼动画的低模怪物，不再是一个方块。目前有两种视觉变体：

| 模型 | 用于 | 资源 |
|---|---|---|
| 红色角怪 | 大部分敌人 | [`assets/models/monster.glb`](assets/models/monster.glb)，312 顶点、8 根骨骼 |
| 黄色长毛怪 | `baseWeight == 2` 的中重量敌人 | [`assets/models/furmonster.glb`](assets/models/furmonster.glb)，1876 顶点、9 根骨骼，预览见 [`furmonster_preview.png`](assets/models/furmonster_preview.png) |

- Blender 源文件：[`monster.blend`](assets/models/monster.blend)、[`furmonster.blend`](assets/models/furmonster.blend)；
- 生成脚本：[`make_monster.py`](tools/blender/make_monster.py)、[`make_furmonster.py`](tools/blender/make_furmonster.py)，用 Blender 4.5 LTS 无界面重建；
- 运行时：cgltf 加载 glTF → `SkinnedModel` 采样骨骼动画 → `SkinnedMesh` + [`skinned.vert`](assets/shaders/skinned.vert) 蒙皮绘制；
- 动画状态：移动时 `Walk`，被阻挡/近战时 `Attack`，其他情况 `Idle`；受击闪白、减重浮动、强化/源石染色和节拍形变继续复用现有 shader；
- 黄色长毛怪按 `kFurMonsterScale = 0.80` 渲染，体型比红色角怪更壮，视觉包围盒约 0.72 宽、0.72 高，仍在一格范围内；
- 模型加载失败时自动回退到红色角怪，再失败则回退方块敌人，不影响游戏启动。

目前“第二种敌人”只是**视觉变体**，生命、重量、速度和技能规则仍沿用原来的重量系统；如果要让它有独立属性，需要后续给 `Game::Enemy` 增加类型字段。

重新生成模型：

```powershell
blender --background --factory-startup --python tools/blender/make_monster.py -- assets/models/monster.glb
blender --background --factory-startup --python tools/blender/make_furmonster.py -- assets/models/furmonster.glb
```

模型约定：1 格 = 1 世界单位，原点在脚底中心，+Y 向上，+Z 朝前，动画全部原地播放。渲染缩放由 `SceneRenderer.cpp` 的 `kMonsterScale` 和 `kFurMonsterScale` 控制。

## Phase 9 共鸣地板

开局共鸣源位于第 5 列、第 6 行的路格。紫蓝色边缘脉动表示地板活跃，默认每 2.5 秒向四邻域的平地扩散，可一直铺到可达的地图边界。坑、高台、入口、终点、障碍、箱子、堵路石头和被淹格会阻挡蔓延。点击共鸣格可看蔓延进度，塔压制时从塔详情查看异常条。共鸣与原地板效果可叠加。

第一波开始后，共鸣扩散和异常条才开始计时。站在共鸣格上的塔会停止该格向外扩散。异常条用 3 秒升满，随后塔眩晕 2 秒并释放被挡敌人。异常条降到 0 后，塔恢复攻击和阻挡，再开始下一轮积攒。眩晕期间仍压制扩散，撤退或阵亡后该格重新计时。空格暂停会冻结游戏时钟，包括共鸣扩散、异常条、战斗和潮汐。按 R 随时重置关卡并恢复初始共鸣源。

**最快演示**　按 1 保持常态。在第 5 列、第 6 行放直线塔并点击它，按空格开波后观察异常条、金色眩晕标记和自动恢复。撤退塔，观察 2.5 秒后向外蔓延。按 2 涨潮，观察紫蓝纹理淡出。退潮后已被冲刷的格子会保留原地板效果，重新开局按 R 恢复初始共鸣源。

试玩关卡共两波 30 名敌人，基地初始生命 50，方便在一局里反复验证地板和环境机制。

关卡初始格在 `LevelMap.h` 的 `kResonanceSeeds` 配置，周期和上限在 `Game.h` 的 `kResonance...` 常量配置。

## Phase 8 三维角标与受击反馈

点选塔、敌人或场景物件时，模型周围会出现浅金角标，坑和特殊地板使用贴面的角标。塔的攻击范围和照明范围仍可查看。角标跟随浮板水位、柱体倒下和敌人动画，关闭侦察面板时立即消失。

投射物命中敌人或石柱、被挡敌人反击塔时，目标短暂闪白。按 **L** 切换演示减重，有效重量下降的敌人会呈青色并轻微浮动。浮动仅用于模型、血条和角标显示。

**最快演示**　按 1 固定常态，在第 2 列、第 6 行路格部署直线塔并朝南。开波后按 L，等第二名敌人到达，再按空格暂停。切选塔、敌人和地板可比较角标，继续运行可看到双方受击闪白。脉冲时长可在 `Game::kHitFlashSeconds` 调整，浮动高度可在 `SceneRenderer.cpp` 的 `LightenLift` 调整。

## Phase 7 阻挡与战术侦察

地面塔可部署在敌人的普通路格上，入口和终点保留给敌人通行。敌人占用格子时仍可部署塔。确认部署的瞬间，地面塔会按阻挡上限拦住同格的敌人，暂停时也可以操作。敌人走进已部署的塔所在格时同样会触发阻挡。塔的朝向决定常规攻击和技能的范围。直线塔可挡 2 名敌人，推击手与牵引手各可挡 1 名，扇形塔阻挡数为 0。浮板上的塔专注射击。路格保留原有路线，超过阻挡上限的敌人会继续走。被挡敌人每秒按攻击力反击，塔撤退、阵亡或被淹后，被挡敌人会继续走。敌人死亡或被技能移走也会腾出一个槽位。

空闲时左键依次优先识别塔、敌人、特殊格和场景物件。塔面板有实时阻挡数，敌人面板有生命、基础与有效重量、推拉资格和状态。源石、治疗、加速、坑、箱子、浮板、石柱和落石也可点击查看。点塔会聚焦，切到敌人或地形会停在当前视角，点空地或右键取消会回全景。

**最快演示**　在第 2 列、第 6 行的路格放一座朝南的直线塔，按 1 固定常态，再按空格开波。约 3 秒后可以看到它挡着两名敌人，第三名经过。按空格暂停后点击敌人，按 L 可现场对比重量与推拉资格。

## Phase 6.1 推拉与重量

**准备阶段按空格或 Enter 开波，战斗中按空格暂停或继续，T 切倍速。** 敌人初始生命值为 20。新增两张 10 费地面卡，沿用选卡、选格、选朝向的部署流程。

| 单位 | 自动技能 |
|---|---|
| Pusher 推击手 | 推正前方第 1 格内的敌人，沿朝向移动 1 格 |
| Puller 牵引手 | 拉正前方第 2 格内的敌人，逆朝向移动 1 格 |

两种位移技能都有独立的 1.4 秒冷却。箱子、落石、石柱、塔、浮板、不可通行的高低差和地图边界会阻挡位移。普通地板上的位移会平滑跨过格界，敌人离开主路后会接回可达路线。

敌人血条上方的小点显示有效重量。重量 1 可以移动，重量 2 按 **L** 开启演示减重后可以移动，重量 3 始终挡住。额外金点表示落坑免疫，这类敌人会在坑边挡住技能。普通敌人进入坑时立即结算击杀并显示下坠，武器和地板照常结算各自的效果。

**最快演示**　按 1 切常态。把推击手放在**第 2 列、第 5 行**并朝南，或者重开后把牵引手放在**第 2 列、第 8 行**并朝北。按 Enter，首个重量 1 敌人会落入两座示范格之间的坑。要对比不同重量，在第二个敌人到达坑旁前按 L，再观察第三个重量 3 敌人为何仍挡住。

## Phase 6 功能地板、石柱与浮板

坐标以下均从 1 开始，按「列、行」读。紫色方印是源石，绿十字是治疗，蓝色横纹是加速。深色凹格是坑。

| 机制 | 当前关卡规则 |
|---|---|
| 源石 | 塔每秒失去 1 HP，最低 1 HP，攻击力 +1。敌人在源石路格停留 0.30 秒后扣 1 HP，继续停留时每秒再扣 1 HP。源石终点让抵达的敌人对基地造成 2 点伤害 |
| 治疗 | 塔每秒恢复 1 HP，上限 10 |
| 加速 | 敌人移速 ×1.4，塔的射击间隔 ×0.65 |
| 石柱 | 6 HP。血量归零后变橙，再承受一次命中才倒下。倒向远离攻击塔的一侧，扫过两格秒杀敌人。落石可选中后用按钮、X 或 Delete 清除。如果落石会堵死有效路线，碎石散开 |
| 浮板与坑 | 涨潮淹没路面后解锁 Float Pad 卡。可在淹没的低地、普通路格、建造格或坑上放板。路格上的敌人可从板下通行。两种塔都能在板上部署，按原价扣费。退潮露出地面时，普通路格和可建地上的塔落地留存，坑和不可建地上的塔阵亡 |

**演示石柱**　按 1 切常态，在第 8 列、第 6 行放蓝塔并朝北。按 V 打开流向，再按 Enter 开波。观察石柱血条归零、下一发击倒、路线上落石变为可撤除对象。点落石再按 X，原路线会恢复。

**演示退潮**　按 2 等水漫过低地，在第 9 列、第 5 行的可建低地和第 9 列、第 7 行的坑上分别放板。想演示橙塔借板落地，可先开波积到 12 费。放塔后按 3 等水退，查看低地塔详情的落地标记，以及坑上的塔消失。箱子与常规塔始终无法直接落在坑里。

源石、治疗和加速塔的示范格分别为第 4 列第 5 行、第 6 列第 6 行和第 2 列第 5 行。点击塔查看实时生命、攻击力和地板效果。可在 [Terrain.cpp](src/Terrain.cpp) 调整地板的周期，在 [Game.cpp](src/Game.cpp) 调整加速倍率。

黑暗中仍能看到地板的彩色标记。标记只提示效果，部署仍需照明。可以先在第 2 列第 5 行放一座朝东的蓝塔，照亮源石和治疗示范格，再部署到这些格子上。

## Phase 5 路线、箱子与镜头

地图仍为 16 列 × 8 行。主路增加了北侧和南侧绕行支路，双金线标记的路格可以放箱。选右侧 **Route Box** 卡片后，点击合法路格即可放置，不需要选择朝向。红色预览表示该格不可放，点击可在窗口标题查看原因。

- **箱子配额**　初始 3 个。箱子只占配额，撤退后返还 1 个。点场上的箱子可查看配额，再用左侧 Retreat 按钮、X 或 Delete 撤退。
- **防堵与改道**　放箱前检查入口和每个存活敌人能否到达终点。敌人占用的格子禁止放箱。箱子放撤后，敌人会从当前位置移到合适的格心，再沿新路线移动。
- **可视化**　V / Tab 显示或隐藏绿色敌人流向箭头。源石风暴中同一开关还控制风场，风场箭头用蓝色到金色标出风速。
- **镜头**　点击已部署塔时拉近观察，直接点另一座塔会在聚焦视距下平移过去。点空地、右键短点、Esc、F 或撤退当前塔后回全景。部署确认和箱子的放撤不触发聚焦，聚焦时仍可手动移动和缩放。

演示路线可先按 V，在北侧横向主路的第 7 列、第 3 行放箱，观察箭头转向北支路。撤箱后主路会重新启用。要演示防堵，可尝试在入口右边的竖路上，第 5 列、第 5 行放箱。这里是两条支路之前的必经格，会显示红色预览。上述行列均从 1 开始编号。

## Phase 4 费用、查看与撤退

开局费用为 10，上限为 99。开波后每游戏秒回复 1 费，蓝色直线塔需要 8 费，橙色高台塔需要 12 费。灰色卡片显示费用不足或再部署倒计时，正式确认朝向时才扣费。

| 操作 | 效果 |
|---|---|
| 左键点击卡牌 | 查看塔种属性并开始部署 |
| 空闲时左键点击场上的塔 | 查看实时 HP、攻击力、朝向和环境状态。蓝色或橙色格为攻击区，黑暗中的黄色格是这座塔的照明区 |
| 点击空地、右键短点或 Esc | 关闭塔详情 |
| 左侧 Retreat 按钮 / X / Delete | 撤退选中塔，返还部署费的一半并向下取整。同塔型等待 10 个游戏秒，另一塔型不受影响 |
| 空格 / T | 暂停或恢复 / 在 1× 和 2× 之间切换 |
| V / Tab | 显隐风暴风场 |

暂停时仍可移动相机、查看、部署或撤退，战斗、费用回复、冻结和冷却倒计时随游戏时钟暂停。撤退后格子立即腾空，费用不超过 99，照明按场上剩余的塔重新计算。HUD 的绘制和命中使用同一份窗口逻辑坐标布局，支持从 640 × 360 放大至最大化。

演示时可先按 5 部署蓝塔，然后按 6 并点击它，查看冰晶与掉血如何同时更新。缩小窗口后点击左侧 Retreat，核对费用增加 4 且原格子腾空。重开后也可按 2 涨潮，再查看并撤退这座低地塔。

## Phase 3 动态环境

Enter 开波后，自动时间轴在第 5 秒涨潮、第 11 秒落潮、第 16 秒进入黑暗。可以在开波前或战斗中用主键盘数字键演示，窗口标题会显示当前环境和自动/手动模式。

| 按键 | 环境 |
|---|---|
| 0 | 按当前波次时间恢复自动切换 |
| 1 | 常态 |
| 2 / 3 | 平滑涨潮 / 平滑落潮 |
| 4 | 黑暗 |
| 5 / 6 | 低温栏 / 源石风暴 |
| V | 显示或隐藏风暴风场 |
| R | 重开并恢复自动模式 |

- **潮汐**：水位在 2.5 秒内平滑过渡。低地被淹后塔身变暗并出现黄色标记，普通攻击以一半速度发射。淹没时塔无法阻挡敌人或发动推拉技能，敌人以一半速度前进。高台和浮板上的塔保持正常攻速，落潮后低地塔恢复。淹没判定使用平均水位，表面波纹仅参与渲染。
- **黑暗**：入口的固定灯照亮第一批可建格。已部署的塔照亮上下左右相邻格，以及朝前最远 5 格的扇形区域。暗区的部署预览为红色，敌人以紫色标识并加速 45%，进入光区后恢复。照明范围跟随塔的地图朝向，旋转相机也能核对。
- **低温栏**：场地结霜并飘雪，敌人减速 40%。在低温中部署的新塔会被冰晶包裹 10 秒，期间停止射击。冰晶上方的蓝条显示剩余冻结时间，换环境后继续倒计时。
- **源石风暴**：风场推动斜向飞行的紫色、橙色尘埃。每座塔有 10 HP，风暴期间每秒扣 1 HP，最低停在 1 HP。橙条显示塔血，窗口标题显示场上最低塔血。退出风暴就停扣，重新进入时从完整的一秒开始计时。
- **风场**：风暴中按 V 切换 3D 箭头。箭头和尘埃共用同一个 X/Z 速度函数，箭头朝向表示风向，箭头越长、颜色越偏金表示风速越高。按 R 重开会关闭风场。

验证时可先按 1，在入口北侧放置面朝南的蓝塔，在入口南侧放置面朝北的橙塔，然后按 2 并用 Enter 开波，观察两座塔的射击差异。按 3 观察恢复。按 R 后直接按 4，先对比入口附近和远处的可建格，再放一座面朝路径的塔，观察光区和敌人状态如何变化。

演示低温与风暴时，可以在开波前按 5 放塔，观察冰晶和蓝条，再按 6 看冻结倒计时继续、橙色血条开始缩短。部署第二座塔时，在选方向阶段按 V，再确认放置，可核对叠加层与部署交互互不干扰。

冻结时长在 `Game::kDeploymentFreezeSeconds` 调整，低温移速和风暴扣血周期在 `Game.cpp` 调整。风向和阵风频率在 `Environment::WindAt` 调整，粒子数量在 `WeatherParticles.cpp` 调整。

## Phase 2 朝向部署原型

地图为 16 列 × 8 行，X 横向、Z 纵深、Y 向上，每格 1 个世界单位。青绿色是可建地面，蓝色是可建高台，土黄色是敌人路径，红色是入口，绿色是基地。

屏幕底部有两张卡。左侧蓝卡是地面直线塔，覆盖正前方 4 格。右侧橙卡是高台扇形塔，前方第 1 排覆盖中间 1 格，第 2、3 排各覆盖 3 格。两种塔都对单个目标发射投射物。敌人离开覆盖格后，飞行中的投射物会失去目标。

1. 左键点一张卡，再把鼠标移到匹配高度的可建格。地面塔也可以选择普通路格。半透明塔会吸附在格子上并显示默认朝北的范围。红色提示当前格不能建塔。
2. 左键锁定格子，移动鼠标选方向。浅色虚格表示正前方，彩色格表示攻击范围。光标离投影格心不到 10 个窗口像素时保留上一次方向。
3. 再点左键正式建塔。按 Enter 开波，窗口标题显示基地生命、击杀数和剩余敌人数。

| 操作 | 效果 |
|---|---|
| WASD / Q、E / 滚轮 | 沿地图平面平移和缩放 |
| 右键拖动或中键拖动 / F | 旋转相机或回全景 |
| 右键短点 | 从选方向退回跟随预览，或从跟随预览取消卡面 |
| 再点同一卡 / Esc | 取消部署。空闲时 Esc 退出 |
| 空格 / Enter / R | 开波或暂停及继续 / 开波 / 重开 |

| 模块 | 输入与输出 |
|---|---|
| `MapGrid` / `Picking` | 高度和格体定义立体地图。射线返回最近的格子坐标 |
| `Deployment` | 卡面、格子、光标与相机矩阵驱动三个部署状态。四个屏幕方向与四个地图方向做一对一投影匹配 |
| `TowerPattern` / `Game` | 保存塔型、位置和朝向。范围预览、索敌和命中复用同一格子判定 |
| `SceneRenderer` | 绘制关卡、虚影、范围地砖和卡面。卡面位置和命中检测共用窗口逻辑坐标 |

本节记录早期两塔原型。当前操作见 [两波试玩](#两波试玩)，波次配置见 `src/WaveManager.h`，塔型覆盖格见 `src/TowerPattern.h`。

## 学习文档

- [第 1 步：打开 OpenGL 窗口并清屏](docs/step-01-window.md)
- [第 2 步：着色器与三角形](docs/step-02-shader-and-triangle.md)
- [第 3 步：固定全景相机与网格](docs/step-03-camera-and-grid.md)
- [第 4 步：格子拾取与聚焦相机](docs/step-04-focus-and-picking.md)
- [第 6 步：Blender 怪物与骨骼动画](docs/step-06-skinned-monster.md)

## 测试

构建后运行无窗口测试，覆盖相机、立体格子拾取、部署回退、旋转后的方向匹配、定向战斗和环境规则：

```powershell
.\build\windows-ninja-debug\camera_picking_test.exe
.\build\windows-ninja-debug\game_test.exe
.\build\windows-ninja-debug\deployment_test.exe
.\build\windows-ninja-debug\environment_test.exe
.\build\windows-ninja-debug\economy_test.exe
.\build\windows-ninja-debug\route_test.exe
.\build\windows-ninja-debug\terrain_test.exe
.\build\windows-ninja-debug\displacement_test.exe
.\build\windows-ninja-debug\blocking_test.exe
.\build\windows-ninja-debug\model_test.exe
```

`model_test` 会加载 2 个骨骼蒙皮怪物模型（`monster.glb`、`furmonster.glb`）和全部 11 个静态 PBR 模型（8 个硬表面资产 + 3 个「灰蕈旧水坝」蘑菇资产 `mushroom_jelly.glb`、`mushroom_glass.glb`、`mushroom_cluster.glb`），校验网格、骨骼/动画采样、正交单位切线帧（`|w| == 1`）、严格接地（`|minY| < 1e-3`，浮板顶面 `Y = 0.13`）以及 111 张内嵌 `256×256` PBR PNG 贴图（含 `BaseColor` 不透明校验）；`route_test` 同时覆盖跨高度传送门寻路、悬崖阻断、放箱防堵与两级活体传送。

或者用 CTest：

```powershell
ctest --test-dir build/windows-ninja-debug --output-on-failure
ctest --test-dir build/windows-ninja-release --output-on-failure
```

## 工具链

仓库使用 CMake 的 Ninja 生成器和 vcpkg manifest 模式：生成器不绑定 Visual Studio 版本，组员使用 VS 2022 或 VS 2026 都可以。需要任一带 C++ 工作负载的 Visual Studio（含 Windows SDK）、CMake 3.25+，以及完整的 vcpkg Git 检出。某些 Visual Studio 安装附带的精简 vcpkg 不含 ports/versions registry，不能用于本项目。项目用 `VCPKG_ROOT` 指向完整的 vcpkg 根目录，避免把某台电脑的绝对路径写进仓库。

在 PowerShell 7 中，先安装完整 vcpkg。这里把 vcpkg 装在用户目录（纯英文路径，避免中文路径问题）；项目路径是纯英文时也可以放在项目的 `.tools\vcpkg`。依赖版本由 [vcpkg.json](vcpkg.json) 的 `builtin-baseline` 锁定，所以更新工具不会改变依赖版本：

```powershell
$vcpkgRoot = Join-Path $env:USERPROFILE 'vcpkg'
if (-not (Test-Path (Join-Path $vcpkgRoot '.vcpkg-root'))) {
    git clone https://github.com/microsoft/vcpkg.git $vcpkgRoot
}
if (-not (Test-Path (Join-Path $vcpkgRoot 'vcpkg.exe'))) {
    & (Join-Path $vcpkgRoot 'bootstrap-vcpkg.bat') -disableMetrics
}
```

缺少 vcpkg 时，上述命令会安装它。接着打开 **x64 Developer PowerShell for Visual Studio**（版本不限；Ninja 需要 `cl.exe` 在环境变量中），进入项目根目录，设置 `VCPKG_ROOT` 后配置和编译：

```powershell
$env:VCPKG_ROOT = "$env:USERPROFILE\vcpkg"
chcp 65001
cmake --preset windows-ninja-debug
cmake --build --preset windows-ninja-debug
.\build\windows-ninja-debug\tower_defense.exe
```

把示例路径换成自己的 vcpkg 目录。普通 PowerShell 里构建会报找不到 C++ 编译器，这是 Ninja + MSVC 对开发环境的要求，不是配置错误。每次打开新的 Developer PowerShell 都要重新设置 `VCPKG_ROOT`。如果个人机器需要不同的生成器或路径，可以创建被 Git 忽略的 `CMakeUserPresets.json` 继承现有 preset，不要修改团队的 [CMakePresets.json](CMakePresets.json)。

> 注意：Visual Studio 的 `vcvars64.bat` 会把 `VCPKG_ROOT` 指向它自带的精简 vcpkg。务必在进入 Developer PowerShell **之后**再设置 `VCPKG_ROOT`，并用 `echo $env:VCPKG_ROOT` 确认它指向你实际安装 vcpkg 的目录，否则 vcpkg 会去用 Visual Studio 自带的精简版本而失败。
>
> 克隆 vcpkg 和下载依赖源码需要能访问 GitHub。如果直连超时，请自行配置代理或使用可访问的 vcpkg 镜像；`run.bat` 不负责下载。
>
> 如果项目路径包含中文，vcpkg 必须放在纯英文路径（例如 `%USERPROFILE%\vcpkg`）；否则 vcpkg 构建端口时会失败。可以用环境变量 `TD_VCPKG_DIR` 指向它。

依赖由 [vcpkg.json](vcpkg.json) 声明，包括 GLFW、GLAD 4.5、GLM、cgltf、stb 和带 GLFW/OpenGL3 后端的 Dear ImGui。首次配置需要网络安装依赖，耗时取决于缓存和机器。如果 vcpkg 下载 GitHub 归档失败，可以手动下载对应版本的 tar 包放进 vcpkg 的 `downloads` 目录，文件名和哈希必须与对应 portfile 一致。

如果本机旧构建目录出现修改头文件后游戏没有重编译的情况，先切换到 UTF-8 代码页，再选新目录配置，例如 `cmake --preset windows-ninja-debug -B build/windows-ninja-debug-utf8`，随后用 `cmake --build build/windows-ninja-debug-utf8` 编译。旧目录已缓存的依赖前缀需要重新配置。

## 双击运行（Windows）

项目根目录的 [run.bat](run.bat) 把加载 Visual Studio 环境、配置、编译和启动串在一起：

- 双击 `run.bat`：Debug 构建并启动游戏；
- `run.bat --release`：Release 构建并启动；
- `run.bat --build-only`：只构建不启动（适合脚本或 CI）。

脚本不下载任何东西，运行前需要：

- 按上面的工具链说明准备好**完整的 vcpkg**。`run.bat` 依次查找 `TD_VCPKG_DIR`、`.tools\vcpkg`、`%USERPROFILE%\vcpkg`；
- 安装 CMake 3.25+ 和带 C++ 工作负载的 Visual Studio（VS 2022/2026 均可）。

> 如果项目路径包含中文（例如本机的 `3D塔防demo`），请把 vcpkg 放在纯英文路径，例如 `%USERPROFILE%\vcpkg`。vcpkg 在非 ASCII 路径下构建端口时会丢失环境变量，导致找不到 `VCPKG_COMMAND`。

首次配置时 vcpkg 仍会按 manifest 安装缺少的依赖，需要网络；依赖齐备后双击只做增量编译，通常几秒钟。需要跳过结束时的按键暂停时，先设置环境变量 `TD_NO_PAUSE=1`。

## 目录结构

```text
.
├── CMakeLists.txt       # 编译目标、C++ 标准和库链接
├── CMakePresets.json    # Ninja 的 Debug/Release 配置（MSVC + vcpkg）
├── vcpkg.json           # 第三方依赖清单
├── run.bat              # 双击构建并启动（自动准备环境）
├── assets/
│   ├── audio/           # F8 节拍彩蛋音轨与拍点配置
│   ├── models/
│   │   ├── monster.glb / furmonster.glb        # 骨骼蒙皮敌人模型
│   │   ├── tower_{linear,fan,pusher,puller}.glb # 4 种硬表面 PBR 贴图防御塔
│   │   ├── route_box.glb / pillar.glb / rubble.glb / float_pad.glb # 场景静态 PBR 资产
│   │   └── mushroom_{jelly,glass,cluster}.glb  # 「灰蕈旧水坝」3 套程序化蘑菇 PBR 资产
│   ├── LTC-LICENSE.txt   # LTC 拟合表许可证与论文引用
│   └── shaders/         # PBR、延迟渲染、Hi-Z、VXGI、体积云、LTC 与后处理着色器
├── docs/
│   ├── examples/triangle/ # 第 2 步的教学用着色器
│   ├── step-01-window.md
│   ├── step-02-shader-and-triangle.md
│   ├── step-03-camera-and-grid.md
│   ├── step-04-focus-and-picking.md
│   └── step-06-skinned-monster.md
├── src/
│   ├── Camera.cpp/.h           # 全景、手动操作、聚焦过渡与电影运镜姿态
│   ├── CinematicCamera.cpp/.h  # F9 23 秒闭环电影巡游轨与 DoF 焦点联动
│   ├── main.cpp                # 窗口、输入、主循环与性能基准入口
│   ├── RenderingBenchmark.cpp/.h # Step 17 固定分辨率隔离回放基准与瓦片直方图采集
│   ├── MapGrid.cpp/.h          # 格子类型、高度、范围与坐标换算
│   ├── Picking.cpp/.h          # 屏幕射线与立体格子求交
│   ├── Game.cpp/.h             # 关卡、放塔、战斗、环境与胜负
│   ├── Deployment.cpp/.h       # 部署状态机、卡面布局和屏幕朝向
│   ├── TowerPattern.h          # 塔型、朝向和覆盖格
│   ├── SceneRenderer.cpp/.h    # 完整场景调度、G-Buffer、延迟贴花与后处理编排
│   ├── RenderPipeline.cpp/.h   # HDR/G-Buffer、Reactive Mask、SSAO、SSR、SSGI、Froxel、DoF、TAA、MB、AE、3D LUT、Bloom
│   ├── PbrRenderer.cpp/.h      # PBR 材质、IBL 与天空渲染
│   ├── SkyAtmosphere.cpp/.h    # Hillaire (2020) 三 LUT 物理大气散射
│   ├── GpuDrivenRenderer.cpp/.h # 纯 GL 4.5 Core Mega-Buffer、Compute 剔除与 MDI Texture2DArray
│   ├── HiZPyramid.cpp/.h       # Min/Max 深度金字塔与调试预览
│   ├── TerrainMaterials.cpp/.h # 四层程序化自然地形材质
│   ├── Vxgi.cpp/.h             # 体素辐射度注入、各向同性/六方向 Mip 链、锥追踪与切片
│   ├── VolumetricClouds.cpp/.h # 3D 云噪声、时域云层与动态云影
│   ├── LtcAreaLights.cpp/.h    # 矩形面光源与 Heitz 拟合表上传
│   ├── CombatVfxSystem.cpp/.h  # 8192 槽位 GPU 战斗粒子、光束、WBOIT 与折射次表面冰壳
│   ├── PortalRenderer.cpp/.h   # 4 槽位离屏虚拟相机、Lengyel (2007) 斜近平面裁剪与门面透视渲染
│   ├── ShadowMap.cpp/.h / SpotShadowAtlas.cpp/.h # 4 级 CSM/PCSS 与 16 槽位聚光阴影图集
│   ├── WaterFluidSim.cpp/.h    # Compute SWE 浅水波模拟与曲面细分水体
│   ├── SkinnedModel.cpp/.h / SkinnedMesh.cpp/.h # glTF 骨骼蒙皮模型与绘制
│   ├── StaticModel.cpp/.h / StaticMesh.cpp/.h   # glTF 静态 PBR 模型与内嵌贴图绘制
│   ├── RenderDebugPanel.cpp/.h # F1 全中文渲染调试台与实时 GPU 计时
│   └── Shader.cpp/.h / Mesh.cpp/.h / Primitives.cpp/.h # 基础 GL 封装
├── tests/                      # 10 个 CTest 单元测试（含 model_test 全资产校验）
├── tools/
│   ├── benchmark_step17.py          # Step 17 多场景/预设/消融自动回放与 P50/P95/P99 汇总脚本
│   ├── blender/make_monster.py      # 红色角怪生成脚本
│   ├── blender/make_furmonster.py   # 黄色长毛怪生成脚本
│   ├── blender/make_static_assets.py # 8 个静态硬表面 PBR 贴图资产生成脚本
│   ├── blender/make_fungi_assets.py  # 3 个「灰蕈旧水坝」蘑菇 PBR 资产生成脚本
│   └── inspect_glb.py               # GLB 内容检查
└── AGENTS.md                   # 项目协作约定、最新状态与待决定事项
```

后续需要模型、贴图或音频时，在 `assets/` 下新增对应子目录；头文件暂时和源文件一起放在 `src/`，等接口稳定后再考虑 `include/`。

## 依赖版本

`vcpkg.json` 用微软 vcpkg registry 提交 `ae1647e…` 作为 `builtin-baseline`，使依赖解析可重复。vcpkg 工具本身克隆最新版本，以便识别较新的 Visual Studio；工具更新不会改变 baseline 锁定的依赖版本。这个 baseline 尚未由团队确认，属于临时值；团队也需要确认是否接受此 registry 时间点。如果新工具与该 baseline 的端口不兼容，需要团队讨论后再决定是否升级 baseline。
