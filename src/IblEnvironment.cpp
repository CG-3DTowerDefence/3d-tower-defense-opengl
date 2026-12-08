#include "IblEnvironment.h"

#include "ImageDecode.h"

#include <iostream>
#include <memory>

IblEnvironment::FullscreenVao::FullscreenVao() {
    glCreateVertexArrays(1, &id);
}

IblEnvironment::FullscreenVao::~FullscreenVao() {
    glDeleteVertexArrays(1, &id);
}

IblEnvironment::IblEnvironment(const std::filesystem::path& shaderDir, const std::filesystem::path& hdrPath)
    : m_hdrPath(hdrPath),
      m_environmentShader(shaderDir / "fullscreen.vert", shaderDir / "ibl_environment.frag"),
      m_integrationShader(shaderDir / "fullscreen.vert", shaderDir / "ibl_brdf.frag"),
      m_skyViewShader(shaderDir / "fullscreen.vert", shaderDir / "ibl_skyview.frag"),
      m_irradianceShader(shaderDir / "fullscreen.vert", shaderDir / "ibl_irradiance.frag"),
      m_prefilterShader(shaderDir / "fullscreen.vert", shaderDir / "ibl_prefilter.frag") {
    BakeStatic();
    std::cout << (m_externalHdr ? "IBL source: external HDR\n" : "IBL source: procedural sky\n");
}

void IblEnvironment::BakeStatic() {
    const Framebuffer colorFace(m_sky);
    const Framebuffer lutTarget(m_lut);

    std::unique_ptr<Texture2D> source;
    m_externalHdr = false;
    if (!m_hdrPath.empty()) {
        if (const auto image = DecodeHdrImage(m_hdrPath)) {
            source = std::make_unique<Texture2D>(image.width, image.height, GL_RGBA16F, GL_LINEAR);
            glTextureParameteri(source->Id(), GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTextureSubImage2D(source->Id(), 0, 0, 0, image.width, image.height,
                                GL_RGBA, GL_FLOAT, image.rgba.data());
            m_externalHdr = true;
        } else {
            std::cerr << "Could not decode the configured HDR. Using the procedural sky.\n";
        }
    }
    glDeleteQueries(1, &m_precomputeQuery);
    m_precomputeQuery = 0;
    m_precomputeMs.reset();
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);

    // The timer spans the GPU draws, cubemap mip generation and LUT.
    // Prepare the attachments and reusable shaders before beginning the query.
    GLuint query = 0;
    glCreateQueries(GL_TIME_ELAPSED, 1, &query);
    glBeginQuery(GL_TIME_ELAPSED, query);
    try {
        glBindFramebuffer(GL_FRAMEBUFFER, colorFace.Id());
        m_environmentShader.Use();
        m_environmentShader.SetInt("uExternalHdr", m_externalHdr);
        glBindTextureUnit(0, source ? source->Id() : 0);
        DrawFaces(colorFace, m_sky, m_environmentShader, kSkySize, 0);
        // Detach the base level before building its mip chain and sampling it.
        colorFace.AttachFace(m_irradiance, 0, 0);
        glGenerateTextureMipmap(m_sky.Id());
        glBindTextureUnit(0, m_sky.Id());

        m_irradianceShader.Use();
        DrawFaces(colorFace, m_irradiance, m_irradianceShader, kIrradianceSize, 0);
        m_prefilterShader.Use();
        for (int mip = 0; mip < kPrefilterLevels; ++mip) {
            m_prefilterShader.SetFloat("uRoughness", static_cast<float>(mip) / (kPrefilterLevels - 1));
            DrawFaces(colorFace, m_prefiltered, m_prefilterShader, kPrefilterSize >> mip, mip);
        }

        glBindFramebuffer(GL_FRAMEBUFFER, lutTarget.Id());
        glViewport(0, 0, kLutSize, kLutSize);
        m_integrationShader.Use();
        DrawTriangle();
    } catch (...) {
        glEndQuery(GL_TIME_ELAPSED);
        glDeleteQueries(1, &query);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glUseProgram(0);
        throw;
    }
    glEndQuery(GL_TIME_ELAPSED);
    m_precomputeQuery = query;
    glBindTextureUnit(0, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glUseProgram(0);
}

IblEnvironment::~IblEnvironment() {
    glDeleteQueries(1, &m_precomputeQuery);
}

void IblEnvironment::DrawFaces(const Framebuffer& target, const Cubemap& cube, const Shader& shader,
                               int size, int mip) const {
    glViewport(0, 0, size, size);
    for (int face = 0; face < 6; ++face) {
        target.AttachFace(cube, face, mip);
        shader.SetInt("uFace", face);
        DrawTriangle();
    }
}

void IblEnvironment::RebakeFromSkyView(GLuint skyViewLut) {
    if (skyViewLut == 0) {
        return;
    }
    glDisable(GL_FRAMEBUFFER_SRGB);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    glBindFramebuffer(GL_FRAMEBUFFER, m_rebakeFbo.Id());
    m_skyViewShader.Use();
    glBindTextureUnit(0, skyViewLut);
    DrawFaces(m_rebakeFbo, m_dynSky, m_skyViewShader, kDynSkySize, 0);

    // Detach m_dynSky before generating mipmaps and sampling it.
    m_rebakeFbo.AttachFace(m_dynIrradiance, 0, 0);
    glGenerateTextureMipmap(m_dynSky.Id());
    glBindTextureUnit(0, m_dynSky.Id());

    m_irradianceShader.Use();
    DrawFaces(m_rebakeFbo, m_dynIrradiance, m_irradianceShader, kIrradianceSize, 0);

    m_prefilterShader.Use();
    for (int mip = 0; mip < kPrefilterLevels; ++mip) {
        m_prefilterShader.SetFloat("uRoughness", static_cast<float>(mip) / (kPrefilterLevels - 1));
        DrawFaces(m_rebakeFbo, m_dynPrefiltered, m_prefilterShader, kPrefilterSize >> mip, mip);
    }

    glBindTextureUnit(0, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glUseProgram(0);
    m_dynamicReady = true;
}

void IblEnvironment::BindLighting(bool useDynamic) const {
    const bool dyn = useDynamic && m_dynamicReady;
    glBindTextureUnit(4, dyn ? m_dynIrradiance.Id() : m_irradiance.Id());
    glBindTextureUnit(5, dyn ? m_dynPrefiltered.Id() : m_prefiltered.Id());
    glBindTextureUnit(6, m_lut.Id());
}

void IblEnvironment::BindSky() const {
    glBindTextureUnit(4, m_sky.Id());
}

void IblEnvironment::DrawTriangle() const {
    glBindVertexArray(m_triangle.id);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
}

const std::optional<double>& IblEnvironment::PrecomputeMilliseconds() const {
    if (!m_precomputeMs) {
        GLuint available = GL_FALSE;
        glGetQueryObjectuiv(m_precomputeQuery, GL_QUERY_RESULT_AVAILABLE, &available);
        if (available == GL_TRUE) {
            GLuint64 ns = 0;
            glGetQueryObjectui64v(m_precomputeQuery, GL_QUERY_RESULT, &ns);
            m_precomputeMs = static_cast<double>(ns) * 1e-6;
        }
    }
    return m_precomputeMs;
}
