#include "crimson/editor/view_target.hpp"

namespace crimson::editor
{
    ViewTarget::ViewTarget(GpuResourceManager& resources, uint32_t width, uint32_t height)
        : m_resources(resources), m_width(width), m_height(height),
          m_target(resources.CreateRenderTarget({ .Width = width, .Height = height, .ColorFormats = { TextureFormat::RGBA8 } })),
          m_color(resources.GetColorAttachment(m_target, 0)),
          m_scene(resources, width, height)
    {
    }

    ViewTarget::~ViewTarget()
    {
        m_resources.DestroyRenderTarget(m_target);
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

        return { pass, &m_scene, outlined };
    }
}
