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

仓库使用 CMake 的 Visual Studio 2022 x64 生成器和 vcpkg manifest 模式。需要 Visual Studio 2022 C++ 工具链与 Windows SDK、CMake 3.25+，以及完整的 vcpkg Git 检出。某些 Visual Studio 安装附带的精简 vcpkg 不含 ports/versions registry，不能用于本项目。项目用 `VCPKG_ROOT` 指向完整的 vcpkg 根目录，避免把某台电脑的绝对路径写进仓库。

在 PowerShell 7 中，先安装完整 vcpkg。下面的命令会把与 registry baseline 对应的 vcpkg 检出到项目的忽略目录并构建 `vcpkg.exe`：

```powershell
$vcpkgRoot = Join-Path (Get-Location).Path '.tools\vcpkg'
if (-not (Test-Path (Join-Path $vcpkgRoot '.vcpkg-root'))) {
    git clone https://github.com/microsoft/vcpkg.git $vcpkgRoot
    git -C $vcpkgRoot checkout ae1647e301508ab20eb38c757f3e407b32306e4c
}
if (-not (Test-Path (Join-Path $vcpkgRoot 'vcpkg.exe'))) {
    & (Join-Path $vcpkgRoot 'bootstrap-vcpkg.bat') -disableMetrics
}
$env:VCPKG_ROOT = $vcpkgRoot
```

缺少 vcpkg 时，上述命令会安装它；之后每次打开新终端都要设置 `VCPKG_ROOT`。接着在项目根目录配置和编译：

```powershell
cmake --preset windows-msvc-vcpkg-debug
cmake --build --preset windows-msvc-vcpkg-debug
.\build\windows-msvc-vcpkg-debug-full-vcpkg\Debug\tower_defense.exe
```

当前窗口切片只需要 GLFW 和 GLAD 4.5，所以 [vcpkg.json](vcpkg.json) 暂时只声明这两个依赖。开始相机/矩阵、模型导入、贴图或 ImGui 调试界面时，再分别加入 GLM、Assimp、stb 和 ImGui。首次配置时，vcpkg 会根据 manifest 安装当前需要的依赖；安装需要网络，耗时取决于缓存和机器。

## 目录结构

```text
.
├── CMakeLists.txt       # 编译目标、C++ 标准和库链接
├── CMakePresets.json    # Windows x64 Debug 配置
├── vcpkg.json           # 第三方依赖清单
├── src/
│   └── main.cpp         # 程序入口、窗口和最小渲染循环
└── AGENTS.md            # 项目协作约定与待决定事项
```

后续模块需要头文件或素材时再创建 `include/` 和 `assets/`，避免现在放空目录。

## 依赖版本

`vcpkg.json` 暂用微软 vcpkg registry 提交 `ae1647e…`，使依赖解析可重复。这个 baseline 尚未由团队确认，属于临时值；团队也需要确认是否接受此 registry 时间点。
