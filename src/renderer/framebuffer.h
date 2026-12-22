#pragma once

#include <cstdint>

namespace Planets {

struct FramebufferSpecification {
    uint32_t Width = 1280;
    uint32_t Height = 720;
    bool HDR = false; // true = GL_RGBA16F (per scene pass), false = GL_RGBA8 (per ImGui display)
};

class Framebuffer {
public:
    explicit Framebuffer(const FramebufferSpecification& spec);
    ~Framebuffer();

    Framebuffer(const Framebuffer&) = delete;
    Framebuffer& operator=(const Framebuffer&) = delete;

    void Invalidate();
    void Bind();
    void Unbind();
    void Resize(uint32_t width, uint32_t height);

    uint32_t GetColorAttachmentRendererID() const { return m_ColorAttachment; }
    uint32_t GetDepthAttachmentRendererID() const { return m_DepthAttachment; }
    const FramebufferSpecification& GetSpecification() const { return m_Specification; }

private:
    uint32_t m_RendererID = 0;
    uint32_t m_ColorAttachment = 0;
    uint32_t m_DepthAttachment = 0;
    FramebufferSpecification m_Specification;
};

} // namespace Planets
