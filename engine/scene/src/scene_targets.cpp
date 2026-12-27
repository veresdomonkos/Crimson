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
        m_color = m_resources.CreateTexture({ .Width = width, .Height = height, .Format = TextureFormat::RGBA16F, .Usage = TextureUsage::ColorAttachment | TextureUsage::Sampled }, nullptr);
        m_depth = m_resources.CreateTexture({ .Width = width, .Height = height, .Format = TextureFormat::Depth32F, .Usage = TextureUsage::DepthStencilAttachment | TextureUsage::Sampled }, nullptr);
    }

    void SceneTargets::Destroy()
    {
        m_resources.DestroyTexture(m_color);
        m_resources.DestroyTexture(m_depth);
    }
}
