#pragma once
#include <cstdint>

#include "crimson/renderer/resource_manager.hpp"

namespace crimson
{
    // What a view of a scene is drawn to on the way to its own target, all of one size: the scene in linear light, and the
    // outlined meshes' depth
    class SceneTargets
    {
    public:
        SceneTargets(GpuResourceManager& resources, uint32_t width, uint32_t height);
        ~SceneTargets();

        SceneTargets(const SceneTargets&) = delete;
        SceneTargets& operator=(const SceneTargets&) = delete;

        void Resize(uint32_t width, uint32_t height); // between frames

        [[nodiscard]] RenderTargetHandle Hdr() const { return m_hdr; }
        [[nodiscard]] RenderTargetHandle OutlineMask() const { return m_outlineMask; }
    private:
        void Create(uint32_t width, uint32_t height);
        void Destroy();

        GpuResourceManager& m_resources;
        RenderTargetHandle m_hdr;
        RenderTargetHandle m_outlineMask;
    };
}
