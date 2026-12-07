#include "RenderTargets.h"

#include <stdexcept>
#include <string>

Texture2D::Texture2D(int width, int height, GLenum format, GLint filter, int levels) {
    if (width <= 0 || height <= 0 || levels <= 0) {
        throw std::invalid_argument("Texture dimensions must be positive.");
    }
    glCreateTextures(GL_TEXTURE_2D, 1, &m_id);
    if (!m_id) {
        throw std::runtime_error("Could not create an OpenGL texture.");
    }
    glTextureStorage2D(m_id, levels, format, width, height);
    glTextureParameteri(m_id, GL_TEXTURE_MIN_FILTER, filter);
    glTextureParameteri(m_id, GL_TEXTURE_MAG_FILTER, filter);
    glTextureParameteri(m_id, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_id, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

Texture2D::~Texture2D() {
    glDeleteTextures(1, &m_id);
}

Texture2DArray::Texture2DArray(int width, int height, int layers, GLenum format) {
    if (width <= 0 || height <= 0 || layers <= 0) {
        throw std::invalid_argument("Texture array dimensions must be positive.");
    }
    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &m_id);
    if (!m_id) {
        throw std::runtime_error("Could not create an OpenGL texture array.");
    }
    glTextureStorage3D(m_id, 1, format, width, height, layers);
}

Texture2DArray::~Texture2DArray() {
    glDeleteTextures(1, &m_id);
}

Cubemap::Cubemap(int size, int levels) {
    glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &m_id);
    if (!m_id) {
        throw std::runtime_error("Could not create an OpenGL cubemap.");
    }
    glTextureStorage2D(m_id, levels, GL_RGBA16F, size, size);
    glTextureParameteri(m_id, GL_TEXTURE_MIN_FILTER, levels > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTextureParameteri(m_id, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(m_id, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_id, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_id, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_id, GL_TEXTURE_MAX_LEVEL, levels - 1);
}

Cubemap::~Cubemap() {
    glDeleteTextures(1, &m_id);
}

Framebuffer::Framebuffer(const Texture2D& color, const Texture2D* depth) : Framebuffer(&color, depth) {}

Framebuffer::Framebuffer(const std::array<GLuint, 3>& colors, const Texture2D& depth) : Framebuffer() {
    constexpr std::array<GLenum, 3> attachments{GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2};
    for (std::size_t i = 0; i < colors.size(); ++i) {
        glNamedFramebufferTexture(m_id, attachments[i], colors[i], 0);
    }
    glNamedFramebufferTexture(m_id, GL_DEPTH_ATTACHMENT, depth.Id(), 0);
    glNamedFramebufferDrawBuffers(m_id, static_cast<GLsizei>(attachments.size()), attachments.data());
    glNamedFramebufferReadBuffer(m_id, GL_COLOR_ATTACHMENT0);
    Validate();
}

Framebuffer::Framebuffer(const Texture2D* depth) : Framebuffer(nullptr, depth) {}

Framebuffer::Framebuffer() {
    glCreateFramebuffers(1, &m_id);
    if (!m_id) {
        throw std::runtime_error("Could not create an OpenGL framebuffer.");
    }
}

Framebuffer::Framebuffer(const Texture2D* color, const Texture2D* depth) : Framebuffer() {
    if (color) {
        glNamedFramebufferTexture(m_id, GL_COLOR_ATTACHMENT0, color->Id(), 0);
    }
    if (depth) {
        glNamedFramebufferTexture(m_id, GL_DEPTH_ATTACHMENT, depth->Id(), 0);
    }
    const GLenum colorBuffer = color ? GL_COLOR_ATTACHMENT0 : GL_NONE;
    glNamedFramebufferDrawBuffer(m_id, colorBuffer);
    glNamedFramebufferReadBuffer(m_id, colorBuffer);
    Validate();
}

Framebuffer::Framebuffer(const Texture2DArray& depth) : Framebuffer() {
    AttachDepthLayer(depth, 0);
    glNamedFramebufferDrawBuffer(m_id, GL_NONE);
    glNamedFramebufferReadBuffer(m_id, GL_NONE);
    Validate();
}

void Framebuffer::AttachDepthLayer(const Texture2DArray& depth, int layer) const {
    glNamedFramebufferTextureLayer(m_id, GL_DEPTH_ATTACHMENT, depth.Id(), 0, layer);
}

Framebuffer::Framebuffer(const Cubemap& color) : Framebuffer() {
    glNamedFramebufferDrawBuffer(m_id, GL_COLOR_ATTACHMENT0);
    glNamedFramebufferReadBuffer(m_id, GL_COLOR_ATTACHMENT0);
    AttachFace(color, 0, 0);
}

void Framebuffer::AttachFace(const Cubemap& color, int face, int mip) const {
    glNamedFramebufferTextureLayer(m_id, GL_COLOR_ATTACHMENT0, color.Id(), mip, face);
    Validate();
}

void Framebuffer::Validate() const {
    const GLenum status = glCheckNamedFramebufferStatus(m_id, GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        throw std::runtime_error("Incomplete OpenGL framebuffer (status " + std::to_string(status) + ").");
    }
}

Framebuffer::~Framebuffer() {
    glDeleteFramebuffers(1, &m_id);
}

GBuffer::GBuffer(int width, int height)
    : m_width(width), m_height(height),
      m_albedoAo(width, height, GL_RGBA8, GL_NEAREST),
      m_normalRoughness(width, height, GL_RGBA16F, GL_NEAREST),
      m_emissiveMetallic(width, height, GL_RGBA16F, GL_NEAREST),
      m_depth(width, height, GL_DEPTH_COMPONENT24, GL_NEAREST),
      m_framebuffer({m_albedoAo.Id(), m_normalRoughness.Id(), m_emissiveMetallic.Id()}, m_depth) {}

void GBuffer::Begin(bool wireframe) const {
    glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer.Id());
    glViewport(0, 0, m_width, m_height);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glPolygonMode(GL_FRONT_AND_BACK, wireframe ? GL_LINE : GL_FILL);
    constexpr GLfloat clear[4]{};
    constexpr GLfloat farDepth = 1.0F;
    for (GLint attachment = 0; attachment < 3; ++attachment) {
        glClearNamedFramebufferfv(m_framebuffer.Id(), GL_COLOR, attachment, clear);
    }
    glClearNamedFramebufferfv(m_framebuffer.Id(), GL_DEPTH, 0, &farDepth);
}

void GBuffer::BindSamples() const {
    const GLuint textures[]{m_albedoAo.Id(), m_normalRoughness.Id(), m_emissiveMetallic.Id(), m_depth.Id()};
    glBindTextures(12, 4, textures);
}

void GBuffer::UnbindSamples() const {
    glBindTextures(12, 4, nullptr);
}

void GBuffer::TransferDepth(const Framebuffer& target) const {
    glBlitNamedFramebuffer(m_framebuffer.Id(), target.Id(), 0, 0, m_width, m_height,
                           0, 0, m_width, m_height, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
}
