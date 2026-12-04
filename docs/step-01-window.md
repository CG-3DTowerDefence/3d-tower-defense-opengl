# 第 1 步：打开 OpenGL 窗口并清屏

> 注：后续步骤已经多次扩展 `src/main.cpp`，本文的行号对应第 1 步完成时的代码。概念讲解仍然有效，代码已继续演进，见[第 4 步](step-04-focus-and-picking.md)。

## 这一步要看到什么

运行后出现一个 1280×720 的窗口，背景是深蓝灰色。终端打印 OpenGL 版本和显卡名称。关闭窗口后程序正常退出。

## 新概念：渲染循环

窗口显示不是画一次就结束。程序每帧都要处理窗口事件、准备新画面，再交换前后缓冲区；这段重复执行的代码叫渲染循环。本步只画清屏色，没有模型或游戏逻辑。

## 代码位置

主程序在 [`src/main.cpp`](../src/main.cpp)。下面按代码块解释。

### 1. 引入需要的工具（第 1–4 行）

| 行 | 代码 | 作用 |
|---|---|---|
| 1 | `#include <glad/glad.h>` | 引入 OpenGL 函数声明；真正的函数地址要等 context 建好后由 GLAD 加载。 |
| 2 | `#include <GLFW/glfw3.h>` | 引入 GLFW 的窗口、事件和 OpenGL context 接口。 |
| 4 | `#include <iostream>` | 让程序能向终端输出错误、显卡和 OpenGL 版本信息。 |

### 2. 处理窗口尺寸变化（第 6–12 行）

| 行 | 代码 | 作用 |
|---|---|---|
| 6 | `namespace {` | 开始匿名命名空间，让这个回调只在当前 `.cpp` 文件可见。 |
| 8 | `void onFramebufferResized(GLFWwindow*, int width, int height) {` | 定义窗口帧缓冲尺寸变化时调用的函数；窗口指针本步不需要，所以不写参数名。 |
| 9 | `glViewport(0, 0, width, height);` | 告诉 OpenGL 把画面铺到整个帧缓冲区域。左下角是视口起点 `(0, 0)`。 |
| 10 | `}` | 结束回调函数。 |
| 12 | `} // namespace` | 结束匿名命名空间。 |

### 3. 启动 GLFW 并请求 4.5 Core（第 14–29 行）

| 行 | 代码 | 作用 |
|---|---|---|
| 14 | `int main() {` | 程序入口；返回整数给操作系统，`0` 表示成功。 |
| 15 | `if (glfwInit() != GLFW_TRUE) {` | 初始化 GLFW；失败时进入错误分支。 |
| 16 | `std::cerr << ...` | 把初始化错误写到标准错误流，便于在终端看见。 |
| 17 | `return 1;` | 初始化已失败，返回非零退出码。 |
| 18 | `}` | 结束初始化失败分支。 |
| 20–22 | 三个 `glfwWindowHint(...)` | 请求 OpenGL 4.5，并要求 Core Profile。Core Profile 不提供旧式固定管线。 |
| 24 | `GLFWwindow* window = glfwCreateWindow(...)` | 创建 1280×720 窗口；最后两个 `nullptr` 表示暂不指定全屏显示器，也不共享其他窗口的 context。 |
| 25 | `if (window == nullptr) {` | 检查窗口和 OpenGL context 是否创建成功。 |
| 26 | `std::cerr << ...` | 输出创建失败的原因阶段。 |
| 27 | `glfwTerminate();` | 释放已经初始化的 GLFW 全局状态。 |
| 28 | `return 1;` | 创建失败，返回错误码。 |
| 29 | `}` | 结束窗口创建失败分支。 |

### 4. 加载 OpenGL 函数（第 32–45 行）

| 行 | 代码 | 作用 |
|---|---|---|
| 31 | `glfwMakeContextCurrent(window);` | 把新窗口的 OpenGL context 设为当前线程使用。必须先做这一步才能加载 OpenGL 函数。 |
| 32 | `glfwSwapInterval(1);` | 开启垂直同步，让交换缓冲区跟随显示器刷新，避免空转占满 CPU。 |
| 34–39 | `gladLoadGLLoader(...)` 及失败分支 | 让 GLAD 通过 GLFW 找到显卡驱动提供的函数地址；失败时先销毁窗口，再结束 GLFW。 |
| 41 | `glfwSetFramebufferSizeCallback(...)` | 注册尺寸回调；窗口缩放时会更新 OpenGL 视口。 |
| 42–44 | 两个尺寸变量和 `glfwGetFramebufferSize(...)` | 读取初始帧缓冲像素尺寸。它可能和窗口逻辑尺寸不同，例如高 DPI 屏幕。 |
| 45 | `onFramebufferResized(...)` | 手动调用一次回调，设置程序启动时的视口。 |
| 47–48 | 两行 `std::cout` | 打印实际创建的 OpenGL 版本和渲染器名称，方便核对驱动。 |

### 5. 每帧清屏并显示（第 50–62 行）

| 行 | 代码 | 作用 |
|---|---|---|
| 50 | `while (glfwWindowShouldClose(window) == GLFW_FALSE) {` | 只要用户还没关闭窗口，就持续渲染下一帧。 |
| 51 | `glfwPollEvents();` | 读取键盘、鼠标、缩放和关闭等窗口事件。 |
| 53 | `glClearColor(0.12F, 0.18F, 0.24F, 1.0F);` | 设置下一次颜色清屏使用的 RGBA 颜色；每个分量范围是 `0.0` 到 `1.0`。 |
| 54 | `glClear(...)` | 清除颜色缓冲和深度缓冲；本步还没有 3D 几何，深度缓冲先为后续步骤准备。 |
| 56 | `glfwSwapBuffers(window);` | 把已经画好的后缓冲显示出来，同时换一个缓冲区供下一帧绘制。 |
| 57 | `}` | 回到循环开头，开始下一帧。 |
| 59–61 | `glfwDestroyWindow`、`glfwTerminate`、`return 0` | 退出循环后释放窗口和 GLFW，最后报告正常退出。 |

其余空行只用于分组，不执行操作。CMake 部分由 [`CMakeLists.txt`](../CMakeLists.txt) 创建 `tower_defense` 程序目标，并链接 GLFW、GLAD、OpenGL；[`CMakePresets.json`](../CMakePresets.json) 提供 Ninja + MSVC + vcpkg 的 Debug/Release 配置；[`vcpkg.json`](../vcpkg.json) 声明第三方库。

## 运行

先按 [README 的工具链说明](../README.md) 安装完整 vcpkg，再打开 **x64 Developer PowerShell for Visual Studio**，进入项目根目录并运行：

```powershell
$env:VCPKG_ROOT = "$env:USERPROFILE\vcpkg"
cmake --preset windows-ninja-debug
cmake --build --preset windows-ninja-debug
.\build\windows-ninja-debug\tower_defense.exe
```

`VCPKG_ROOT` 要换成自己的 vcpkg 目录。必须在 Developer PowerShell 中构建，因为 Ninja 需要 `cl.exe` 已在环境变量中。首次配置时 vcpkg 会联网安装 GLFW 和 GLAD，耗时取决于网络和缓存。

验收时应看到深蓝灰背景，并在终端看到 OpenGL 版本和显卡名称。

## 可调整的旋钮

- `src/main.cpp` 第 24 行：把 `1280, 720` 改小或改大，观察窗口尺寸变化。
- 第 24 行标题字符串：改成自己的项目名，观察窗口标题变化。
- 第 53 行：改动 RGB 三个数值，观察背景色变化；例如把红色分量调高，背景会偏红。
- `glfwSwapInterval(1)` 这一行：把 `1` 改成 `0` 会关闭垂直同步，帧循环可能更快，也可能让 CPU 更忙。

## 自检问题

1. 为什么必须先创建并设为当前 OpenGL context，才能调用 `gladLoadGLLoader`？
2. `glClearColor` 是立即改屏幕颜色，还是只设置下一次 `glClear` 要用的颜色？
3. 调整窗口大小后，哪段代码让 OpenGL 继续使用整个画面区域？
