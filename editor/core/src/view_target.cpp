#include "crimson/editor/view_target.hpp"

namespace crimson::editor
{
    ViewTarget::ViewTarget(GpuResourceManager& resources, uint32_t width, uint32_t height)
        : m_resources(resources), m_width(width), m_height(height),
          m_scene(resources, width, height)
    {
        Create();
    }

    ViewTarget::~ViewTarget()
    {
        Destroy();
    }

    void ViewTarget::Create()
    {
        m_target = m_resources.CreateRenderTarget({ .Width = m_width, .Height = m_height, .ColorFormats = { TextureFormat::RGBA8 } });
        m_color = m_resources.GetColorAttachment(m_target, 0);

        // The outlined meshes' depth, drawn like a shadow, so their shaders decide their shape there too
        m_outlineMask = m_resources.CreateRenderTarget({ .Width = m_width, .Height = m_height, .DepthFormat = TextureFormat::Depth32F });
    }

    void ViewTarget::Destroy()
    {
        m_resources.DestroyRenderTarget(m_target);
        m_resources.DestroyRenderTarget(m_outlineMask);
    }

    void ViewTarget::FitTo(glm::uvec2 size, float deltaTime)
    {
        constexpr float kSettleSeconds = 0.15f;

        m_sinceAsked = size == m_asked ? m_sinceAsked + deltaTime : 0.0f;
        m_asked = size;

        if (size == glm::uvec2(m_width, m_height) || m_sinceAsked < kSettleSeconds)
            return;

        m_width = size.x;
        m_height = size.y;

        Destroy();
        Create();
        m_scene.Resize(m_width, m_height);
    }

    float ViewTarget::Aspect() const
    {
        return static_cast<float>(m_width) / static_cast<float>(m_height);
    }

    SceneViewInfo ViewTarget::ViewFrom(const CameraView& view, ConstEntity outlined) const
    {
        const PassInfo pass{
            .Target = m_target,
            .Clear = { .Flags = ClearFlags::Color | ClearFlags::Depth, .Color = glm::vec4(0.02f, 0.02f, 0.035f, 1.0f) },
            .View = { .ViewProj = view.GetViewProj(), .CameraPosition = view.Position }
        };

        return { pass, &m_scene, { outlined, m_outlineMask } };
    }
}
