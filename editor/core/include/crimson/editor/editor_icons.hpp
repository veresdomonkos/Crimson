#pragma once
#include <string>
#include <string_view>

#include <crimson/renderer/gpu_cache.hpp>
#include <crimson/renderer/resource_handles.hpp>

namespace crimson::editor
{
    struct IconContext
    {
        GpuResourceManager& Gpu;
    };

    // The images of the editor's own UI are made from the executable's copy of them, the first time they are asked for
    struct IconTraits
    {
        using Key = std::string;
        using Resource = TextureHandle;
        using Context = IconContext;

        static constexpr bool kOnRequest = true;

        // The path is relative to editor/core/resources. Nothing if the image can't be used, which is logged.
        static std::optional<Resource> Upload(const Context& context, const Key& path);
        static void Destroy(GpuResourceManager& gpu, const Resource& icon);
    };

    // The images of the editor's own UI, which have nothing to do with a project's assets. Get only reads, and Sync makes the
    // ones that were asked for, between frames.
    class EditorIcons
    {
    public:
        explicit EditorIcons(GpuResourceManager& gpuResources);

        EditorIcons(const EditorIcons&) = delete;
        EditorIcons& operator=(const EditorIcons&) = delete;

        // The path is relative to editor/core/resources. Gives the invalid handle until the Sync after it was asked for, and
        // if the image can't be used.
        [[nodiscard]] TextureHandle Get(std::string_view path);

        // Makes the icons that were asked for. It has to run between frames.
        void Sync();
    private:
        GpuCache<IconTraits> m_icons;
    };
}
