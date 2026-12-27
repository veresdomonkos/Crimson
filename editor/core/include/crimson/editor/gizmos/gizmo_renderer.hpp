#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include <crimson/core/embedded_resource.hpp>
#include <crimson/renderer/camera_data.hpp>
#include <crimson/renderer/frame_recorder.hpp>
#include <crimson/renderer/resource_manager.hpp>

#include "crimson/editor/gizmos/gizmos.hpp"

namespace crimson::editor
{
    // As S_Gizmo.hlsl takes it
    struct GizmoVertex
    {
        glm::vec3 Position; // where it is in clip space, and how deep what it stands for is
        glm::vec3 Anchor;   // where the scene's depth is looked up, and how much of the alpha is left behind that
        uint32_t Color = 0; // RGBA8, with red in the lowest byte
    };

    struct GizmoGeometry
    {
        std::vector<GizmoVertex> Vertices;
        std::vector<uint32_t> Indices;
    };

    // The triangles of a list for a picture of that size, with sizes at the UI's scale
    void BuildGizmoGeometry(GizmoGeometry& geometry, const GizmoList& list, const CameraView& view, glm::uvec2 size, float scale);

    // Draws a list over a scene's picture, fading what the scene's depth hides. Its buffers change in Record, which is
    // called while a frame is recorded.
    class GizmoRenderer
    {
    public:
        GizmoRenderer(GpuResourceManager& gpu, std::span<const EmbeddedFile> engineResources);
        ~GizmoRenderer();

        GizmoRenderer(const GizmoRenderer&) = delete;
        GizmoRenderer& operator=(const GizmoRenderer&) = delete;

        void Record(FrameRecorder& frame, const GizmoList& list, const CameraView& view, TextureHandle color, TextureHandle depth,
                    glm::uvec2 size, float scale);
    private:
        GpuResourceManager& m_gpu;
        ShaderHandle m_shader;
        MaterialHandle m_material;
        VertexBufferHandle m_vertexBuffer;
        IndexBufferHandle m_indexBuffer;
        size_t m_vertexCapacity = 0;
        size_t m_indexCapacity = 0;
        GizmoGeometry m_geometry;
    };
}
