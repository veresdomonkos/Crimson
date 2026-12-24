#pragma once
#include <cstdint>

#include <crimson/renderer/camera_data.hpp>
#include <crimson/renderer/resource_manager.hpp>
#include <crimson/scene/scene_renderer.hpp>
#include <crimson/scene/scene_targets.hpp>

namespace crimson::editor
{
    // The picture a viewport shows, and what a scene goes through on the way to it
    class ViewTarget
    {
    public:
        ViewTarget(GpuResourceManager& resources, uint32_t width, uint32_t height);
        ~ViewTarget();

        ViewTarget(const ViewTarget&) = delete;
        ViewTarget& operator=(const ViewTarget&) = delete;

        [[nodiscard]] TextureHandle GetTexture() const { return m_color; }
        [[nodiscard]] float Aspect() const;

        // What the renderer needs to draw a scene into this from the view
        [[nodiscard]] SceneViewInfo ViewFrom(const CameraView& view, ConstEntity outlined) const;
    private:
        GpuResourceManager& m_resources;
        uint32_t m_width;
        uint32_t m_height;
        RenderTargetHandle m_target;
        TextureHandle m_color;
        SceneTargets m_scene;
    };
}
