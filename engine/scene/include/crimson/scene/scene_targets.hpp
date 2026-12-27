#pragma once
#include <cstdint>

#include "crimson/renderer/resource_manager.hpp"

namespace crimson
{
    // What a view of a scene is drawn to on the way to its own target, at the view's size: the scene in linear light, and its depth, which what is drawn over it can sample
    class SceneTargets
    {
    public:
        SceneTargets(GpuResourceManager& resources, uint32_t width, uint32_t height);
        ~SceneTargets();

        SceneTargets(const SceneTargets&) = delete;
        SceneTargets& operator=(const SceneTargets&) = delete;

        void Resize(uint32_t width, uint32_t height); // between frames

        [[nodiscard]] TextureHandle Color() const { return m_color; }
        [[nodiscard]] TextureHandle Depth() const { return m_depth; }
    private:
        void Create(uint32_t width, uint32_t height);
        void Destroy();

        GpuResourceManager& m_resources;
        TextureHandle m_color;
        TextureHandle m_depth;
    };
}
