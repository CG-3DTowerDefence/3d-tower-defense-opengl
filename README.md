# 3D Tower Defense

四人小组的计算机图形学期末项目：使用 C++17 和 OpenGL 4.5 Core 制作 3D 塔防游戏。
项目协作约定和待决定事项见 [AGENTS.md](AGENTS.md)。

## 当前垂直切片

现在的程序只做一件事：创建 OpenGL 窗口并用固定颜色清屏。它用来确认窗口、OpenGL context、函数加载和逐帧刷新这一条最短链路。

| 模块 | 输入 | 输出 | 坐标约定 | 当前验收 |
|---|---|---|---|---|
| 窗口与渲染循环 | 窗口尺寸、窗口事件 | OpenGL 4.5 Core context、清屏画面 | 暂无场景坐标 | 窗口打开，背景色可见，终端打印 OpenGL 与显卡信息 |

地图、地形、相机和玩法模块的接口与坐标约定会在对应模块开始时定义；目前仍待决定地图 32×32 的含义。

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

当前窗口切片只需要 GLFW 和 GLAD 4.5，所以 [vcpkg.json](vcpkg.json) 暂时只声明这两个依赖。开始相机/矩阵、模型导入、贴图或 ImGui 调试界面时，再分别加入 GLM、Assimp、stb 和 ImGui。首次配置时，vcpkg 会根据 manifest 安装当前需要的依赖；安装需要网络，耗时取决于缓存和机器。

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
├── src/
│   └── main.cpp         # 程序入口、窗口和最小渲染循环
└── AGENTS.md            # 项目协作约定与待决定事项
```

后续模块需要头文件或素材时再创建 `include/` 和 `assets/`，避免现在放空目录。

## 依赖版本

`vcpkg.json` 用微软 vcpkg registry 提交 `ae1647e…` 作为 `builtin-baseline`，使依赖解析可重复。vcpkg 工具本身克隆最新版本，以便识别较新的 Visual Studio；工具更新不会改变 baseline 锁定的依赖版本。这个 baseline 尚未由团队确认，属于临时值；团队也需要确认是否接受此 registry 时间点。如果新工具与该 baseline 的端口不兼容，需要团队讨论后再决定是否升级 baseline。
