#pragma once
#include <cstdint>

#include <glm/vec2.hpp>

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

        // Makes new textures for a size that differs. Call before this frame's picture is used, as the handle changes.
        void FitTo(glm::uvec2 size);

        [[nodiscard]] TextureHandle GetTexture() const { return m_color; }
        // Of the scene that was last drawn into this, for what is drawn over it
        [[nodiscard]] TextureHandle GetDepth() const { return m_scene.Depth(); }
        [[nodiscard]] float Aspect() const;
        [[nodiscard]] glm::uvec2 Size() const { return { m_width, m_height }; }

        // What the renderer needs to draw a scene into this from the view
        [[nodiscard]] SceneViewInfo ViewFrom(const CameraView& view, ConstEntity outlined) const;
    private:
        void Create();
        void Destroy();

        GpuResourceManager& m_resources;
        uint32_t m_width;
        uint32_t m_height;
        TextureHandle m_color;
        TextureHandle m_outlineMask;
        SceneTargets m_scene;
    };
}
