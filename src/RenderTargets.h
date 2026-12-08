#pragma once

#include <glad/glad.h>
#include <array>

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
    explicit Framebuffer(const std::array<GLuint, 2>& colors);
    explicit Framebuffer(const std::array<GLuint, 3>& colors);
    Framebuffer(const std::array<GLuint, 3>& colors, const Texture2D& depth);
    Framebuffer(const std::array<GLuint, 4>& colors, const Texture2D& depth);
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

class GBuffer {
public:
    GBuffer(int width, int height);
    GLuint DepthTexture() const { return m_depth.Id(); }
    GLuint NormalTexture() const { return m_normalRoughness.Id(); }
    GLuint VelocityTexture() const { return m_velocity.Id(); }
    void Begin(bool wireframe) const;
    void BeginDecals() const;
    void EndDecals() const;
    void BindSamples() const;
    void UnbindSamples() const;
    void TransferDepth(const Framebuffer& target) const;

private:
    int m_width;
    int m_height;
    Texture2D m_albedoAo;
    Texture2D m_normalRoughness;
    Texture2D m_emissiveMetallic;
    Texture2D m_velocity;
    Texture2D m_depth;
    Framebuffer m_framebuffer;
    Framebuffer m_decalFramebuffer;
};
