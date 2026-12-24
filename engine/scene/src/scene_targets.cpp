#include "crimson/scene/scene_targets.hpp"

namespace crimson
{
    SceneTargets::SceneTargets(GpuResourceManager& resources, uint32_t width, uint32_t height)
        : m_resources(resources)
    {
        Create(width, height);
    }

    SceneTargets::~SceneTargets()
    {
        Destroy();
    }

    void SceneTargets::Resize(uint32_t width, uint32_t height)
    {
        Destroy();
        Create(width, height);
    }

    void SceneTargets::Create(uint32_t width, uint32_t height)
    {
        m_hdr = m_resources.CreateRenderTarget({ .Width = width, .Height = height, .ColorFormats = { TextureFormat::RGBA16F }, .DepthFormat = TextureFormat::Depth32F });

        // The outlined meshes' depth, drawn like a shadow, so their shaders decide their shape there too
        m_outlineMask = m_resources.CreateRenderTarget({ .Width = width, .Height = height, .DepthFormat = TextureFormat::Depth32F });
    }

    void SceneTargets::Destroy()
    {
        m_resources.DestroyRenderTarget(m_hdr);
        m_resources.DestroyRenderTarget(m_outlineMask);
    }
}
