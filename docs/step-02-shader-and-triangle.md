# 第 2 步：着色器与三角形

> 注：第 3 步已经重写了 `main.cpp` 并改用 `mesh.vert` / `mesh.frag`，第 4 步又加入了拾取和相机聚焦。本文的 `triangle.*` 保留作本步对照，行号对应第 2 步完成时的代码。

## 这一步要看到什么

运行后，深蓝灰背景中央出现一个三色三角形：上顶点偏红、左下偏绿、右下偏蓝，三个顶点之间颜色平滑过渡。

- 拖动窗口改变大小，三角形保持形状比例，不会被横向拉宽或压扁；
- 终端仍然打印 OpenGL 版本和显卡名称；
- 如果把着色器改错，终端会打印带文件名的编译错误，程序以非零退出码结束，而不是黑屏硬撑。

这一步第一次把数据送进 GPU 并画出来，是后续所有 3D 内容的地基。

## 新概念

### 1. 渲染管线

CPU 不再逐像素画画，它只做三件事：

1. 把顶点数据上传到显存（VBO）；
2. 告诉 OpenGL 如何解释这些字节（VAO + `glVertexAttribPointer`）；
3. 发出一次绘制命令（`glDrawArrays`）。

之后 GPU 依次执行：顶点着色器 → 图元装配 → 光栅化 → 片元着色器 → 写入帧缓冲。我们写的 GLSL 只覆盖其中两个可编程阶段。

### 2. 两级着色器

- **顶点着色器**：每个顶点执行一次，必须给 `gl_Position` 赋值（裁剪空间坐标），也可以把数据通过 `out` 传给下一阶段；
- **片元着色器**：每个被三角形覆盖的像素执行一次，给 `FragColor` 赋值。

顶点着色器输出的 `vColor` 和片元着色器输入的 `vColor` 同名同类型，GPU 会在三角形内部做线性插值——所以三个顶点颜色不同，中间就是渐变。

### 3. VAO 和 VBO

- **VBO**（`GL_ARRAY_BUFFER`）存的是原始字节，它不知道里面有几个 float、哪几个是位置；
- **VAO** 记录“从当前绑定的 VBO 里，按什么规则取属性”：位置在偏移 0、3 个 float，颜色在偏移 12、3 个 float。

绘制时只要绑定 VAO，整套属性配置就恢复了。VAO 是 OpenGL 4.5 Core 的必需品，没有它无法绘制。

### 4. NDC 与宽高比

顶点现在直接写在 **NDC**（Normalized Device Coordinates）里：x、y、z 都在 `-1` 到 `1`，视口会把 `(-1, -1)` 映射到左下角、`(1, 1)` 映射到右上角。

问题在于：NDC 的 1 个单位横向占 `W/2` 像素，纵向占 `H/2` 像素。窗口是 16:9 时，同样的 NDC 位移横向像素更多，形状会被拉宽。顶点着色器里除以宽高比，就是为了抵消这件事：

```glsl
gl_Position = vec4(aPosition.x / uAspect, aPosition.y, aPosition.z, 1.0);
```

下一步做投影矩阵后，这个 uniform 会被 `projection * view * model` 取代。

## 代码结构

| 文件 | 职责 |
|---|---|
| [`src/main.cpp`](../src/main.cpp) | 窗口、OpenGL context、顶点上传、每帧绘制与清理 |
| [`src/Shader.h`](../src/Shader.h) / [`src/Shader.cpp`](../src/Shader.cpp) | 着色器文件的读取、编译、链接、uniform 设置，RAII 释放 |
| [`docs/examples/triangle/triangle.vert`](examples/triangle/triangle.vert) | 顶点着色器：NDC 变换与颜色传递 |
| [`docs/examples/triangle/triangle.frag`](examples/triangle/triangle.frag) | 片元着色器：输出插值后的颜色 |
| [`CMakeLists.txt`](../CMakeLists.txt) | 增加 GLM 依赖、`TD_SHADER_DIR` 编译宏、`/utf-8` |

## main.cpp 分块讲解

行号对应本文写作时的版本。

### 1. 着色器目录宏（第 11–13 行）

| 行 | 代码 | 作用 |
|---|---|---|
| 11–13 | `#ifndef TD_SHADER_DIR ...` | 保证这个文件只能通过 CMake 构建；宏由 [CMakeLists.txt](../CMakeLists.txt) 注入，值是仓库里 `assets/shaders` 的绝对路径。直接拿 IDE 单独编译会立即报错，而不是运行时才找不到文件。 |

### 2. 顶点数据（第 17–31 行）

| 行 | 代码 | 作用 |
|---|---|---|
| 20–23 | `struct Vertex` | 一个顶点由 3 个位置 float + 3 个颜色 float 组成，共 24 字节。这种“位置和颜色挨着放”的布局叫交错布局。 |
| 27–31 | `kTriangleVertices` | 三个顶点，位置都在 NDC 内，z 为 0。 |

内存布局：

```text
字节偏移:  0   4   8   12  16  20
字段:     x   y   z   r   g   b
```

### 3. 着色器对象（第 76–80 行）

| 行 | 代码 | 作用 |
|---|---|---|
| 77 | `std::filesystem::u8path(TD_SHADER_DIR)` | 用 UTF-8 解释宏里的路径，避免组员的项目目录含中文时打开文件失败。 |
| 80 | `Shader shader(...)` | 构造时立即读取、编译、链接两个文件；失败会抛异常，被第 135 行的 `catch` 接住。 |

### 4. 上传顶点并配置属性（第 82–105 行）

| 行 | 代码 | 作用 |
|---|---|---|
| 82–85 | `glGenVertexArrays` / `glGenBuffers` | 各申请一个对象编号，0 表示失败（这里没有检查，属于最小切片的简化）。 |
| 87–88 | 绑定 VAO 和 VBO | 之后的属性配置会记录进当前 VAO。 |
| 89–91 | `glBufferData` | 把整个顶点数组一次性复制到显存；`GL_STATIC_DRAW` 表示数据不会每帧变化。 |
| 94–97 | 位置属性 | 索引 0，读 3 个 float，步长 24 字节，偏移 0。 |
| 100–103 | 颜色属性 | 索引 1，读 3 个 float，步长 24 字节，偏移 12。 |
| 105 | `glBindVertexArray(0)` | 解绑，防止后面的代码误改这套配置。 |

`glVertexAttribPointer` 的索引 0 和 1，必须和着色器里的 `layout (location = 0/1)` 对应。

### 5. 每帧绘制（第 107–131 行）

| 行 | 代码 | 作用 |
|---|---|---|
| 107 | `glEnable(GL_DEPTH_TEST)` | 开启深度测试。现在三个顶点 z 都是 0，看不出效果，但为下一个立方体切片准备好。 |
| 114–119 | 读取帧缓冲尺寸并算宽高比 | 每帧读取，窗口缩放、拖到不同 DPI 的显示器都能得到正确值。 |
| 121 | `glClear(...)` | 清除颜色和深度缓冲。 |
| 123–124 | `Use()` + `SetFloat("uAspect", ...)` | 激活着色器程序，再设置 uniform。注意顺序不能反。 |
| 126–128 | 绑定 VAO + `glDrawArrays(GL_TRIANGLES, 0, 3)` | 画 3 个顶点组成一个三角形。 |
| 130 | `glfwSwapBuffers` | 交换前后缓冲，显示这一帧。 |

### 6. 清理（第 133–144 行）

| 行 | 代码 | 作用 |
|---|---|---|
| 133–134 | 删除 VBO 和 VAO | 它们不归 `Shader` 管，需要手动释放。 |
| 135–140 | `catch (const std::exception&)` | 着色器失败时打印驱动日志，销毁窗口并返回 1。 |
| 142–144 | 销毁窗口、结束 GLFW | 正常退出路径。 |

## Shader 类的设计

### 为什么用 RAII

`glCreateProgram` 返回一个 `GLuint`，它不会自动释放。如果只写函数而不管所有权，很容易在异常路径漏掉 `glDeleteProgram`。`Shader` 用析构函数负责释放，构造失败时在 `catch` 里把已经创建的对象清理干净再重新抛出。

### 为什么禁止拷贝

两个 `Shader` 拷贝持有同一个 `GLuint`，析构时会 `glDeleteProgram` 两次，第二次就是使用已释放的对象。所以拷贝构造和拷贝赋值被 `delete`，只允许移动：移动后源对象的 `m_program` 变成 0，析构时什么都不做（见 `std::exchange`）。

### 编译和链接

1. `ReadFile` 用二进制方式读整个文件；
2. `CompileStage` 创建 shader、上传源码、编译，失败时读取 `GL_INFO_LOG_LENGTH` 并取日志；
3. 链接程序，失败同样取 `GL_PROGRAM_INFO_LOG`；
4. 链接完成后，shader 对象本身就可以删除了——程序已经持有编译结果。

### uniform 设置

`SetFloat`/`SetVec3`/`SetMat4` 每次调用 `glGetUniformLocation`。这个查询不算贵，但每帧查同一个名字并不必要；等材质系统变复杂后可以缓存位置。现在保持简单。

如果着色器里没有用到某个 uniform，编译器会把它优化掉，`glGetUniformLocation` 返回 `-1`，之后 `glUniform*` 调用会被静默忽略——不会报错，这是排错时容易困惑的点。

## 着色器文件

### triangle.vert

| 部分 | 作用 |
|---|---|
| `#version 450 core` | 必须和 context 的 4.5 Core 匹配。 |
| `layout (location = 0/1) in ...` | 接收 VAO 配置的第 0/1 号属性。 |
| `uniform float uAspect` | 由 CPU 每帧传入的宽高比。 |
| `out vec3 vColor` | 传给片元着色器，会被插值。 |
| `gl_Position = ...` | 必须赋值；这是顶点在裁剪空间中的位置。 |

### triangle.frag

`in vec3 vColor` 接收插值后的颜色，直接作为 `FragColor` 输出。片元着色器没有 `gl_Position` 这种必填项，但必须声明一个 `out` 颜色变量。

## CMake 的改动

- `find_package(glm CONFIG REQUIRED)` 和 `glm::glm`：GLM 是头文件数学库，这一步的 `Shader` 接口已经用到 `glm::mat4`，下一步相机也会直接用；
- `TD_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets/shaders"`：把源码目录编译进程序。修改 `.vert`/`.frag` 后重新构建即可，不需要额外的“拷贝资源到输出目录”步骤；
- MSVC 增加 `/utf-8`：源文件里有中文字符串和注释，避免编译器按本地代码页解释导致乱码或 C4819 警告。

## 运行

和之前相同，在 **x64 Developer PowerShell** 中：

```powershell
$env:VCPKG_ROOT = "$env:USERPROFILE\vcpkg"
cmake --preset windows-ninja-debug
cmake --build --preset windows-ninja-debug
.\build\windows-ninja-debug\tower_defense.exe
```

首次配置会安装 GLM。如果 vcpkg 下载 GitHub 归档失败，可以手动下载对应版本的 tar 包放进 `vcpkg/downloads`，文件名和 SHA512 必须与 `vcpkg/ports/glm/portfile.cmake` 一致。

## 验收

- [ ] 三角形出现在窗口中央，三个顶点颜色不同且内部渐变；
- [ ] 把窗口拉成很宽或很窄，三角形不出现明显拉伸；
- [ ] 终端打印 `OpenGL: 4.5...` 和显卡名称；
- [ ] 故意把 `triangle.frag` 里的分号删掉，重新构建运行，终端显示编译错误和文件路径，退出码为 1；
- [ ] 恢复着色器后重新构建，一切正常。

## 可调整的旋钮

- [`src/main.cpp`](../src/main.cpp) 第 27–31 行：改顶点位置，观察三角形形状；改颜色，观察渐变。
- [`docs/examples/triangle/triangle.vert`](examples/triangle/triangle.vert) 第 14 行：把 `/ uAspect` 去掉，重新构建，把窗口拉宽，观察三角形被拉宽——这能直观说明投影矩阵为什么必要。
- [`src/main.cpp`](../src/main.cpp) 第 108 行：改背景色。
- 第 107 行：注释掉 `glEnable(GL_DEPTH_TEST)`，当前画面不变；等画多个重叠物体时才会出现前后穿插。
- [`src/main.cpp`](../src/main.cpp) 第 17–18 行：改窗口初始尺寸。

## 自检问题

1. 顶点数据只上传一次，为什么每帧只需要调用 `glDrawArrays`，不需要重新传数据？
2. VAO 和 VBO 各自负责什么？如果把 `glVertexAttribPointer` 写在 `glBindVertexArray(0)` 之后，会发生什么？
3. 为什么 16:9 窗口里顶点着色器要除以宽高比？下一步用什么取代它？
4. `Shader` 构造时片元着色器编译失败，已经编译成功的顶点着色器由谁释放？
5. `glGetUniformLocation` 返回 `-1` 时，`glUniform1f` 会报错吗？这会给排错带来什么影响？
6. 为什么 `Shader` 允许移动但禁止拷贝？
