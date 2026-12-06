# 第 6 步：Blender 怪物与骨骼动画

## 这一步要看到什么

开局按 **Enter** 开波后，路上的敌人不再是一个方块，而是红色的小怪物：

- 有身体、头、角、眼睛、前后腿和手臂；
- 移动时腿和手臂交替摆动（`Walk`）；
- 被塔挡住、近战时挥动手臂（`Attack`）；
- 静止时轻微呼吸摆动（`Idle`）；
- 受击闪白、重量减浮、强化/源石染色仍然生效。

模型加载失败时，游戏会自动回退到原来的方块敌人，不会阻止启动。

## 新概念

### 1. glTF / GLB

Blender 导出的 `.glb` 是一个自包含的 3D 资产：

```text
GLB
├── 节点树（armature、mesh、骨骼）
├── 网格 primitive（POSITION / NORMAL / JOINTS_0 / WEIGHTS_0）
├── 材质（baseColorFactor）
├── skin（关节列表 + inverseBindMatrices）
└── animations（Idle / Walk / Attack）
```

它比 FBX 更适合本项目：文本/二进制结构清晰、单文件、跨工具稳定。

### 2. 骨骼蒙皮

每个顶点不直接跟着模型走，而是受最多 4 根骨骼影响：

```text
skinnedPosition = Σ weight[i] × jointMatrix[joint[i]] × position
```

- `joints` 是骨骼索引；
- `weights` 是权重，四个加起来等于 1；
- `jointMatrix = boneWorld × inverseBind`；
- `inverseBind` 把“绑定姿态”下的顶点变回骨骼局部空间。

本项目的怪物采用**刚性分件蒙皮**：身体绑定 spine、头绑定 head、左右腿分别绑定 leg.L/leg.R。这样不需要自动权重，低模风格也足够。

### 3. 动画采样

glTF 动画由“通道”组成：

```text
channel: targetNode = leg.L, path = rotation
sampler: input = 时间数组, output = 四元数数组
```

播放时：

1. 按时间在关键帧之间插值（位置/缩放线性，旋转 slerp）；
2. 组合每根骨骼的局部 TRS；
3. 乘父骨骼得到世界矩阵；
4. 乘 inverseBind 得到最终蒙皮矩阵；
5. 上传到 shader 的 `uJoints[64]`。

### 4. 蒙皮着色器

[skinned.vert](assets/shaders/skinned.vert) 接收位置、颜色、法线、骨骼索引和权重，计算：

```glsl
mat4 skin = uJoints[j0] * w0 + uJoints[j1] * w1 + ...;
vec4 world = uModel * skin * vec4(position, 1.0);
```

片元着色器继续复用 [mesh.frag](assets/shaders/mesh.frag)，所以受击闪白、黑暗照明、风暴染色、强化色都不需要重写。

## Blender 生成流程

脚本：[tools/blender/make_monster.py](tools/blender/make_monster.py)

1. 清空场景，创建 4 个材质：身体、腹部、角、眼睛；
2. 用方块拼出身体、头、鼻、角、眼睛、腿、手臂、尾巴；
3. 每个部件按骨骼名建立顶点组，刚性绑定到骨骼；
4. 建立 8 根骨骼：root、hips、spine、head、arm.L/R、leg.L/R；
5. 创建三个 Action：`Idle`（2 秒循环）、`Walk`（1 秒循环）、`Attack`（0.83 秒）；
6. 每个 Action 放一条 NLA track，保证 glTF 导出稳定的 clip 名称；
7. 导出 `.glb`，保存 `.blend`。

命令：

```powershell
blender --background --factory-startup --python tools/blender/make_monster.py -- assets/models/monster.glb
```

生成结果可以用 [tools/inspect_glb.py](tools/inspect_glb.py) 检查：

```powershell
python -I tools/inspect_glb.py assets/models/monster.glb
```

## 模型约定

- 1 格 = 1 世界单位；
- 原点在**脚底中心**，底面 y = 0；
- +Y 向上，+Z 朝前；
- 动画全部原地播放，不带根位移；
- 角色高度约 0.6，占地不超过 1 格；
- Blender 是 Z-up、正面朝 -Y，glTF 导出器会转换成 Y-up、+Z 朝前。

## C++ 代码结构

| 文件 | 职责 |
|---|---|
| [src/SkinnedModel.h](src/SkinnedModel.h) / [.cpp](src/SkinnedModel.cpp) | cgltf 加载、骨骼、动画通道、关节矩阵计算；不依赖 OpenGL |
| [src/SkinnedMesh.h](src/SkinnedMesh.h) / [.cpp](src/SkinnedMesh.cpp) | 蒙皮顶点 VAO/VBO/EBO 与绘制 |
| [assets/shaders/skinned.vert](assets/shaders/skinned.vert) | 骨骼矩阵蒙皮 |
| [src/SceneRenderer.cpp](src/SceneRenderer.cpp) | 加载模型、选择动画、计算朝向、绘制敌人 |
| [tests/model_test.cpp](tests/model_test.cpp) | 无窗口验证网格、骨骼、clip 和关节矩阵 |
| [tools/blender/make_monster.py](tools/blender/make_monster.py) | Blender 生成脚本 |

### 加载与评估

`SkinnedModel::Load`：

- `cgltf_parse_file` + `cgltf_load_buffers`；
- 找到带 `mesh + skin` 的节点；
- 读取 8 个 joint 的 bind TRS 和 inverse bind；
- 合并 4 个 primitive 的顶点，材质颜色写入顶点色；
- 读取三个动画的 translation/rotation/scale 通道；
- 建立 parent-first 的骨骼顺序。

`SkinnedModel::ComputeJointMatrices(clip, time, out)`：

- 对每根骨骼采样局部 TRS；
- 按父骨骼顺序累乘世界矩阵；
- 乘 inverseBind 得到蒙皮矩阵；
- `time` 会被 clamp 到 clip 持续时间；循环播放由调用方用 `fmod` 处理。

### 动画状态

`SceneRenderer::DrawEnemyModel` 根据模拟状态选择 clip：

| 条件 | clip |
|---|---|
| `enemy.blockedBy` 有值 | `Attack`，时间取 `meleeProgress` |
| 有 `forced` 或 `movementTarget` | `Walk` |
| 其他 | `Idle` |

朝向：

- 被阻挡时面向塔格；
- 被推/拉时面向位移方向；
- 正常移动时面向 `movementTarget`。

模型通过 `glm::translate × rotateY(yaw) × scale(...)` 放到 `EnemyDisplayPosition`。

### 第二种模型

`SceneRenderer` 现在同时加载两个模型：

- `monster.glb`：红色角怪，`kMonsterScale = 0.90`；
- `furmonster.glb`：黄色长毛怪，`kFurMonsterScale = 0.80`，1876 顶点、9 根骨骼，预览见 [`furmonster_preview.png`](../assets/models/furmonster_preview.png)。

选择规则由 `SceneRenderer::UsesFurModel` 决定：

```text
baseWeight == 2  -> 黄色长毛怪
其他             -> 红色角怪
红色模型缺失     -> 长毛怪兜底
```

长毛怪的原始包围盒约为 0.9×0.9×0.9，渲染时缩到 0.80 倍，视觉包围盒约 0.72×0.72，仍然控制在一格范围内；血条高度和选中角标也按长毛怪单独调整。拾取仍使用 `Game` 的敌人 AABB，因此最外圈毛发尖端不参与拾取，但身体主体可以正常选中。当前它只是**视觉变体**，生命、重量、速度等规则仍沿用原来的重量系统。

## 可调整参数

| 位置 | 参数 | 作用 |
|---|---|---|
| [SceneRenderer.cpp](src/SceneRenderer.cpp) | `kMonsterScale` / `kFurMonsterScale` | 两种模型的渲染缩放，默认 0.90 / 0.50 |
| [SkinnedModel.h](src/SkinnedModel.h) | `kMaxBones` | shader 骨骼上限，默认 64 |
| [skinned.vert](assets/shaders/skinned.vert) | `uJoints[64]` | 骨骼矩阵数组 |
| [make_monster.py](tools/blender/make_monster.py) | 各部件尺寸、骨骼位置、关键帧 | 重新生成红色角怪 |
| [make_furmonster.py](tools/blender/make_furmonster.py) | 毛发、骨骼、动作 | 重新生成黄色长毛怪 |
| [SceneRenderer.cpp](src/SceneRenderer.cpp) | `UsesFurModel` / `DrawEnemyModel` | 改第二模型的分配和动画状态 |

## 测试与验收

```powershell
.\build\windows-ninja-debug\model_test.exe
ctest --test-dir build/windows-ninja-debug --output-on-failure
```

`model_test` 验证：

- 网格、索引、骨骼非空；
- `Idle` / `Walk` / `Attack` 存在；
- 每个 clip 的关节矩阵都是有限值；
- `Walk` 在 0 秒和 0.25 秒的关节矩阵不同；
- 绑定姿态矩阵有效。

手工验收：

- [x] 开波后敌人显示为带角/眼睛的小怪物；
- [x] 移动时腿和手臂摆动；
- [x] 被塔挡住时攻击动作；
- [x] 受击闪白、减重浮动、强化染色仍生效；
- [x] 模型加载失败时回退方块；
- [x] 10 个测试全部通过。

## 当前限制与后续

- 目前只有走路/攻击/受击的硬切换，没有动画混合；
- 落坑仍使用原来的方块下坠表现；
- 还没有死亡动作和尸体消失动画；
- 三种重量目前共用两套视觉模型（红怪/长毛怪），属性仍沿用重量系统；
- 如果要做 Fast/Armored 的独立属性，建议复用已有骨架，做颜色/尺寸/附件差异，并在 `Game::Enemy` 增加类型字段，而不是只改渲染层；
- 以后可以加 0.15 秒的 clip 交叉淡入淡出，避免状态切换时动作瞬变。

## 自检问题

1. `inverseBind` 的作用是什么？如果漏乘它会发生什么？
2. 为什么关节矩阵要在 CPU 端计算，而不是每帧在顶点着色器里重建整棵骨骼树？
3. 为什么动画时间要 `fmod` 到 clip 持续时间？Attack 为什么用 clamp？
4. 为什么模型必须原地动画，不能带根位移？
5. 为什么 `Game` 不应该知道模型或 OpenGL？
6. 如果新增一种怪物，应该复用哪些数据，改哪些状态？
7. 如果模型加载失败，程序如何回退？这层 fallback 应该放在渲染层还是模拟层？
8. 第二模型为什么要缩放到 0.50？如果直接使用原始大小，拾取、血条和相邻格子会出现什么问题？
