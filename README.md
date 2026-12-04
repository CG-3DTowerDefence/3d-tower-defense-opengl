# 3D Tower Defense

四人小组的计算机图形学期末项目：使用 C++17 和 OpenGL 4.5 Core 制作 3D 塔防游戏。
项目协作约定和待决定事项见 [AGENTS.md](AGENTS.md)。

## 当前垂直切片

程序现在会创建 OpenGL 窗口，画出 16 列 × 8 行的网格；底部是一行中文防御塔卡栏，DP 随时间恢复。按住塔卡拖到地图格子上松开即可放置，整个放置过程相机保持全景不动。它确认了窗口、着色器、网格上传、MVP 变换、固定相机、屏幕射线拾取和拖动放置这条链路。

| 模块 | 输入 | 输出 | 坐标约定 | 当前验收 |
|---|---|---|---|---|
| 窗口与渲染循环 | 窗口尺寸、窗口事件 | OpenGL 4.5 Core context、逐帧画面 | Y 向上 | 窗口打开，终端打印 OpenGL 与显卡信息 |
| 固定全景相机 | 地图 AABB、场景视口尺寸 | View/Projection 矩阵、占屏 90% 的距离 | 右手系，目标在包围盒中心 | 16:9、4:3、窄窗口下网格四角都在画面内 |
| 网格与拾取 | 16×8 格、1 单位/格、鼠标位置 | 网格线、悬停格 | 地图中心在原点，地面 y = 0 | 场景视口内拾取正确，底部 UI 不误触 |
| 部署费用 | 时间 `dt` | 整数 DP、回复进度 | 初始 10，上限 40 | 每 1.5 秒 +1，满费停止 |
| 防御塔放置 | 塔卡拖动、悬停格 | 塔实例、扣费 | 一塔一格，塔底 y = 0 | 放置全程相机不动，绿/红高亮、取消不扣费 |
| 底部 UI | DP、三张塔卡、中文字体 | ImGui 卡栏、按下卡片 | 屏幕空间，高 120 逻辑像素 | 中文显示正常，场景视口不被遮挡 |
| 着色器与网格上传 | `mesh.vert/.frag`、顶点和索引 | 每帧画面 | 顶点在模型/世界空间 | `uTint` / `uAlpha` 正确，着色器错误有日志 |

相机方向已确定：常态固定全景，放置塔时相机也不移动；`Camera` 里的聚焦能力暂时保留，供以后查看塔详情时使用。下一步补升级/出售，再接入路径、敌人和波次。

地图、地形和玩法模块的接口与坐标约定会在对应模块开始时定义；当前切片暂用 16×8 格，最终地图尺寸和高度图采样方式仍待决定。

## 操作

- 按住底部塔卡，拖到地图格子上松开左键：放置；
- 拖动时绿色表示可放置，红色表示不可放置；
- 放置全程相机保持全景不动；
- 右键 / `Esc`：取消拖动；
- 费用不足的塔卡置灰，不能拖动。

## 学习文档

- [第 1 步：打开 OpenGL 窗口并清屏](docs/step-01-window.md)
- [第 2 步：着色器与三角形](docs/step-02-shader-and-triangle.md)
- [第 3 步：固定全景相机与网格](docs/step-03-camera-and-grid.md)
- [第 4 步：格子拾取与聚焦相机](docs/step-04-focus-and-picking.md)
- [第 5 步：防御塔拖动放置与部署费用](docs/step-05-tower-placement.md)
- [防御塔系统设计草案](docs/design-tower-system.md)

## 测试

构建后运行两个无窗口测试：

```powershell
.\build\windows-ninja-debug\camera_picking_test.exe
.\build\windows-ninja-debug\tower_system_test.exe
```

或者用 CTest：

```powershell
ctest --test-dir build/windows-ninja-debug --output-on-failure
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

当前切片需要 GLFW、GLAD 4.5、GLM 和 Dear ImGui，所以 [vcpkg.json](vcpkg.json) 声明这四个依赖。开始模型导入或贴图时，再加入 Assimp 和 stb。首次配置时，vcpkg 会根据 manifest 安装当前需要的依赖；安装需要网络，耗时取决于缓存和机器。如果 vcpkg 下载 GitHub 归档失败，可以手动下载对应版本的 tar 包放进 vcpkg 的 `downloads` 目录，文件名和哈希必须与对应 portfile 一致。

> UI 中文字体在运行时读取 Windows 自带的微软雅黑/黑体/宋体，不提交字体文件。如果系统缺少这些字体，界面中文可能显示为问号，终端会打印警告。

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
│   └── shaders/
│       ├── mesh.vert    # 3D 网格顶点着色器（MVP 变换）
│       ├── mesh.frag
│       ├── triangle.vert # 第 2 步的教学用着色器
│       └── triangle.frag
├── docs/
│   ├── design-tower-system.md   # 防御塔系统设计草案
│   ├── step-01-window.md
│   ├── step-02-shader-and-triangle.md
│   ├── step-03-camera-and-grid.md
│   ├── step-04-focus-and-picking.md
│   └── step-05-tower-placement.md
├── src/
│   ├── Camera.cpp       # 全景/聚焦相机与过渡
│   ├── Camera.h
│   ├── GameUi.cpp       # ImGui 底部栏与中文字体
│   ├── GameUi.h
│   ├── main.cpp         # 程序入口、拖动状态、输入和绘制
│   ├── MapGrid.cpp      # 地图尺寸与格子坐标换算
│   ├── MapGrid.h
│   ├── Mesh.cpp         # VAO/VBO/EBO 的封装
│   ├── Mesh.h
│   ├── Picking.cpp      # 屏幕射线与地面求交
│   ├── Picking.h
│   ├── Primitives.cpp   # 网格线、立方体、高亮面的顶点数据
│   ├── Primitives.h
│   ├── Shader.cpp       # 着色器编译、链接和 uniform 设置
│   ├── Shader.h
│   ├── TowerRenderer.cpp # 方块塔与幽灵塔
│   ├── TowerRenderer.h
│   ├── TowerSystem.cpp  # DP、占格、放置、升级、出售
│   └── TowerSystem.h
├── tests/
│   ├── camera_picking_test.cpp  # 相机状态机与拾取
│   └── tower_system_test.cpp    # DP 与塔逻辑
└── AGENTS.md            # 项目协作约定与待决定事项
```

后续需要模型、贴图或音频时，在 `assets/` 下新增对应子目录；头文件暂时和源文件一起放在 `src/`，等接口稳定后再考虑 `include/`。

## 依赖版本

`vcpkg.json` 用微软 vcpkg registry 提交 `ae1647e…` 作为 `builtin-baseline`，使依赖解析可重复。vcpkg 工具本身克隆最新版本，以便识别较新的 Visual Studio；工具更新不会改变 baseline 锁定的依赖版本。这个 baseline 尚未由团队确认，属于临时值；团队也需要确认是否接受此 registry 时间点。如果新工具与该 baseline 的端口不兼容，需要团队讨论后再决定是否升级 baseline。
