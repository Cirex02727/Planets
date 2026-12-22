#include "plpch.h"
#include "framebuffer.h"

#include <glad/glad.h>

namespace Planets {

Framebuffer::Framebuffer(const FramebufferSpecification& spec)
    : m_Specification(spec) {
    Invalidate();
}

Framebuffer::~Framebuffer() {
    glDeleteFramebuffers(1, &m_RendererID);
    glDeleteTextures(1, &m_ColorAttachment);
    glDeleteTextures(1, &m_DepthAttachment);
}

void Framebuffer::Invalidate() {
    if (m_RendererID) {
        glDeleteFramebuffers(1, &m_RendererID);
        glDeleteTextures(1, &m_ColorAttachment);
        glDeleteTextures(1, &m_DepthAttachment);
        m_RendererID = 0;
        m_ColorAttachment = 0;
        m_DepthAttachment = 0;
    }

    glCreateFramebuffers(1, &m_RendererID);

    // 1. Color Attachment (GL_RGBA16F per HDR scene pass, GL_RGBA8 per output ImGui)
    GLenum internalFormat = m_Specification.HDR ? GL_RGBA16F : GL_RGBA8;
    glCreateTextures(GL_TEXTURE_2D, 1, &m_ColorAttachment);
    glTextureStorage2D(m_ColorAttachment, 1, internalFormat, m_Specification.Width, m_Specification.Height);
    glTextureParameteri(m_ColorAttachment, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(m_ColorAttachment, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(m_ColorAttachment, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_ColorAttachment, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glNamedFramebufferTexture(m_RendererID, GL_COLOR_ATTACHMENT0, m_ColorAttachment, 0);

    // 2. Depth Attachment campionabile (32-bit float per Reverse-Z infinito)
    glCreateTextures(GL_TEXTURE_2D, 1, &m_DepthAttachment);
    glTextureStorage2D(m_DepthAttachment, 1, GL_DEPTH_COMPONENT32F, m_Specification.Width, m_Specification.Height);
    glTextureParameteri(m_DepthAttachment, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(m_DepthAttachment, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTextureParameteri(m_DepthAttachment, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_DepthAttachment, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glNamedFramebufferTexture(m_RendererID, GL_DEPTH_ATTACHMENT, m_DepthAttachment, 0);

    if (glCheckNamedFramebufferStatus(m_RendererID, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        PL_CORE_ERROR("[Framebuffer] Framebuffer non completo!");
    }
}

void Framebuffer::Bind() {
    glBindFramebuffer(GL_FRAMEBUFFER, m_RendererID);
    glViewport(0, 0, m_Specification.Width, m_Specification.Height);
}

void Framebuffer::Unbind() {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Framebuffer::Resize(uint32_t width, uint32_t height) {
    if (width == 0 || height == 0 || width > 8192 || height > 8192) {
        return;
    }
    m_Specification.Width = width;
    m_Specification.Height = height;
    Invalidate();
}

} // namespace Planets
