#pragma once

#include <glad/glad.h>

class Texture2D {
public:
    Texture2D(int width, int height, GLenum format, GLint filter, int levels = 1);
    ~Texture2D();
    Texture2D(const Texture2D&) = delete;
    Texture2D& operator=(const Texture2D&) = delete;
    GLuint Id() const { return m_id; }

private:
    GLuint m_id = 0;
};

class Texture2DArray {
public:
    Texture2DArray(int width, int height, int layers, GLenum format);
    ~Texture2DArray();
    Texture2DArray(const Texture2DArray&) = delete;
    Texture2DArray& operator=(const Texture2DArray&) = delete;
    GLuint Id() const { return m_id; }

private:
    GLuint m_id = 0;
};

class Cubemap {
public:
    Cubemap(int size, int levels);
    ~Cubemap();
    Cubemap(const Cubemap&) = delete;
    Cubemap& operator=(const Cubemap&) = delete;
    GLuint Id() const { return m_id; }

private:
    GLuint m_id = 0;
};

class Framebuffer {
public:
    Framebuffer(const Texture2D& color, const Texture2D* depth = nullptr);
    explicit Framebuffer(const Texture2D* depth);
    explicit Framebuffer(const Texture2DArray& depth);
    explicit Framebuffer(const Cubemap& color);
    ~Framebuffer();
    Framebuffer(const Framebuffer&) = delete;
    Framebuffer& operator=(const Framebuffer&) = delete;
    GLuint Id() const { return m_id; }
    void AttachDepthLayer(const Texture2DArray& depth, int layer) const;
    void AttachFace(const Cubemap& color, int face, int mip) const;

private:
    Framebuffer(const Texture2D* color, const Texture2D* depth);
    Framebuffer();
    void Validate() const;
    GLuint m_id = 0;
};
