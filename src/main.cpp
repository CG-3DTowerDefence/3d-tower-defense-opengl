#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <iostream>

namespace {

void onFramebufferResized(GLFWwindow*, int width, int height) {
    glViewport(0, 0, width, height);
}

} // namespace

int main() {
    if (glfwInit() != GLFW_TRUE) {
        std::cerr << "GLFW 初始化失败。\n";
        return 1;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow* window = glfwCreateWindow(1280, 720, "3D Tower Defense", nullptr, nullptr);
    if (window == nullptr) {
        std::cerr << "创建 OpenGL 4.5 Core 窗口失败。\n";
        glfwTerminate();
        return 1;
    }

    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    if (gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) == 0) {
        std::cerr << "GLAD 加载 OpenGL 函数失败。\n";
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }

    glfwSetFramebufferSizeCallback(window, onFramebufferResized);
    int framebufferWidth = 0;
    int framebufferHeight = 0;
    glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);
    onFramebufferResized(window, framebufferWidth, framebufferHeight);

    std::cout << "OpenGL: " << glGetString(GL_VERSION) << '\n';
    std::cout << "显卡: " << glGetString(GL_RENDERER) << '\n';

    while (glfwWindowShouldClose(window) == GLFW_FALSE) {
        glfwPollEvents();

        glClearColor(0.12F, 0.18F, 0.24F, 1.0F);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        glfwSwapBuffers(window);
    }

    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
