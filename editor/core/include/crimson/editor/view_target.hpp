#pragma once
#include <cstdint>

#include <glm/vec2.hpp>

#include <crimson/renderer/camera_data.hpp>
#include <crimson/renderer/frame_recorder.hpp>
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

        // Resizes once the size asked for stayed the same for a moment, as each size costs new pipelines. Until then the
        // picture is drawn scaled. Call between frames, as a resize makes a new texture.
        void FitTo(glm::uvec2 size, float deltaTime);

        // A panel can show a new picture before any view is drawn into it, so it is cleared until a frame that did was drawn
        void ClearNew(FrameRecorder& frame) const;
        void MarkCleared() { m_isNew = false; }

        [[nodiscard]] TextureHandle GetTexture() const { return m_color; }
        [[nodiscard]] float Aspect() const;

        // What the renderer needs to draw a scene into this from the view
        [[nodiscard]] SceneViewInfo ViewFrom(const CameraView& view, ConstEntity outlined) const;
    private:
        void Create();
        void Destroy();

        GpuResourceManager& m_resources;
        uint32_t m_width;
        uint32_t m_height;
        RenderTargetHandle m_target;
        TextureHandle m_color;
        bool m_isNew = true;
        RenderTargetHandle m_outlineMask;
        SceneTargets m_scene;

        glm::uvec2 m_asked{ 0 };
        float m_sinceAsked = 0.0f;
    };
}
