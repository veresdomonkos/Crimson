#include "crimson/editor/editor_icons.hpp"

#include <crimson/core/log.hpp>
#include <crimson/assets/gpu/texture_upload.hpp>
#include <crimson/renderer/resource_manager.hpp>

#include "crimson/editor/editor_resources.hpp"

namespace crimson::editor
{
    std::optional<TextureHandle> IconTraits::Upload(const Context& context, const Key& path)
    {
        const EmbeddedFile* file = FindEmbeddedFile(GetEditorResources(), path);
        if (!file)
        {
            LOG_ERROR("[Editor] No embedded icon at '{}'", path);
            return std::nullopt;
        }

        // Not sRGB and without mips, as the UI draws it as it is
        std::optional<Texture> decoded = textures::Decode(file->Data);
        if (!decoded)
            return std::nullopt;

        decoded->Srgb = false;
        decoded->Mips = false;

        const TextureHandle texture = gpu_textures::Create(context.Gpu, *decoded);
        if (!texture)
            return std::nullopt;

        return texture;
    }

    void IconTraits::Destroy(GpuResourceManager& gpu, const Resource& icon)
    {
        gpu.DestroyTexture(icon);
    }

    EditorIcons::EditorIcons(GpuResourceManager& gpuResources)
        : m_icons(gpuResources, IconContext{ gpuResources })
    {
    }

    TextureHandle EditorIcons::Get(std::string_view path)
    {
        const std::string key(path);
        m_icons.Request(key);

        const TextureHandle* found = m_icons.Find(key);
        return found ? *found : TextureHandle::Invalid();
    }

    void EditorIcons::Sync()
    {
        m_icons.Sync();
        m_icons.DestroyRetired();
    }
}
