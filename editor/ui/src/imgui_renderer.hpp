#pragma once
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

#include <crimson/core/embedded_resource.hpp>
#include <crimson/renderer/frame_recorder.hpp>
#include <crimson/renderer/gpu_cache.hpp>
#include <crimson/renderer/resource_handles.hpp>
#include <crimson/renderer/resource_manager.hpp>
#include <imgui.h>

namespace crimson::editor::ui
{
    // An ImGui texture and the id it was given, which goes with it
    struct ImGuiTexture
    {
        TextureHandle Handle;
        ImTextureID Id = 0;
    };

    struct ImGuiTextureContext
    {
        GpuResourceManager& Gpu;
        std::vector<std::byte>& Rows; // reused for each update
    };

    // What ImGui's textures ask the renderer for, which is what it sets their status to: create (WantCreate), update the rects
    // that changed (WantUpdates) and destroy (WantDestroy)
    struct ImGuiTextureChanges
    {
        std::vector<ImTextureData*> Added;
        std::vector<ImTextureData*> Changed;
        std::vector<ImTextureData*> Removed;
    };

    struct ImGuiTextureSource
    {
        [[nodiscard]] ImGuiTextureChanges Take() const;
    };

    // How ImGui's textures are made on the GPU, for a GpuCache of them. The traits give each one the id it is drawn by and its
    // status, which ImGui goes by. The ones that are destroyed are not waited for: the resource manager keeps a texture that
    // frames in flight may still use until they are done.
    struct ImGuiTextureTraits
    {
        using Key = ImTextureData*;
        using Resource = ImGuiTexture;
        using Context = ImGuiTextureContext;
        using ChangeSource = ImGuiTextureSource;

        // Nothing if the texture can't be made, which is logged, and ImGui asks again next frame
        static std::optional<Resource> Upload(const Context& context, const Key& texture);
        static bool Update(const Context& context, Resource& resource, const Key& texture);
        static void Destroy(GpuResourceManager& gpu, const Resource& resource);

        // The texture has no copy from now on, which is what ImGui is told
        static void Dropped(const Context& context, const Key& texture);
    };

    // Draws ImGui's draw data through the engine's own API: one shared material, a texture for each draw by its
    // properties, and ImGui's own textures (the fonts) kept as engine textures. It needs an ImGui context for as long as
    // it lives.
    class ImGuiRenderer
    {
    public:
        ImGuiRenderer(GpuResourceManager& gpu, std::span<const EmbeddedFile> engineResources);
        ~ImGuiRenderer();

        ImGuiRenderer(const ImGuiRenderer&) = delete;
        ImGuiRenderer& operator=(const ImGuiRenderer&) = delete;

        // Records a pass that draws the data on top of its target. The caller says where and what it clears. This sets what
        // makes it an ImGui pass: an overlay, with the projection of the display. Everything is copied, so the draw data
        // can go before the frame is submitted.
        void Record(FrameRecorder& frame, const ImDrawData& drawData, PassInfo pass);

    private:
        void UpdateBuffers(const ImDrawData& drawData);

        GpuResourceManager& m_gpu;
        ShaderHandle m_shader;
        MaterialHandle m_material;

        VertexBufferHandle m_vertexBuffer;
        IndexBufferHandle m_indexBuffer;
        size_t m_vertexCapacity = 0; // in bytes
        size_t m_indexCapacity = 0;

        // Reused for each frame
        std::vector<ImDrawVert> m_vertices;
        std::vector<ImDrawIdx> m_indices;
        std::vector<std::byte> m_textureRows;

        GpuCache<ImGuiTextureTraits> m_textures;
    };
}
