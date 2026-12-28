#include "crimson/editor/inspector/type_plugin.hpp"

#include <algorithm>
#include <filesystem>

#include "crimson/editor/system_shell.hpp"
#include "plugins.hpp"

namespace crimson::editor
{
    TypePlugins MakeTypePlugins()
    {
        std::vector<std::unique_ptr<TypePlugin>> plugins;

        plugins.push_back(MakeMaterialPlugin());
        plugins.push_back(MakeTexturePlugin());
        plugins.push_back(MakeMeshPlugin());
        plugins.push_back(MakeShaderPlugin());
        plugins.push_back(MakeScenePlugin());
        plugins.push_back(MakeMeshRendererPlugin());
        plugins.push_back(MakeCameraPlugin());
        plugins.push_back(MakeLightPlugin());
        plugins.push_back(MakeColliderPlugin());
        plugins.push_back(MakeTriggerPlugin());

        return TypePlugins(std::move(plugins));
    }

    void OpenOutside(const AssetInfo& asset, EditorContext& editor)
    {
        const std::filesystem::path file = editor.Session.GetAssets().Database().GetFilePath(asset.Id);

        if (!file.empty())
            shell::OpenInDefaultApp(file);
    }

    const TypePlugin* TypePlugins::For(const TypeInfo& type) const
    {
        if (const auto cached = m_cache.find(&type); cached != m_cache.end())
            return cached->second;

        const auto found = std::ranges::find_if(m_plugins, [&](const std::unique_ptr<TypePlugin>& plugin) { return plugin->Handles(type); });
        const TypePlugin* plugin = found != m_plugins.end() ? found->get() : nullptr;

        m_cache.emplace(&type, plugin);
        return plugin;
    }

    size_t TypePlugins::PlaceOf(const TypePlugin& plugin) const
    {
        const auto found = std::ranges::find(m_plugins, &plugin, &std::unique_ptr<TypePlugin>::get);
        return static_cast<size_t>(found - m_plugins.begin());
    }

    std::vector<std::unique_ptr<InspectorAddon>> TypePlugins::MakeAddons(const TypeInfo& type) const
    {
        std::vector<std::unique_ptr<InspectorAddon>> addons;

        for (const std::unique_ptr<TypePlugin>& plugin : m_plugins)
        {
            if (!plugin->Handles(type))
                continue;

            if (std::unique_ptr<InspectorAddon> addon = plugin->MakeAddon())
                addons.push_back(std::move(addon));
        }

        return addons;
    }

    bool TypePlugins::DrawsField(const FieldInfo& field) const
    {
        return std::ranges::any_of(m_plugins, [&](const std::unique_ptr<TypePlugin>& plugin) { return plugin->Handles(*field.Owner) && plugin->DrawsField(field); });
    }

    bool TypePlugins::HasOpen(const AssetInfo& asset, const TypeRegistry& types) const
    {
        const TypeInfo* type = types.Listed(asset.Type);
        const TypePlugin* plugin = type ? For(*type) : nullptr;

        return plugin && plugin->HasOpen();
    }

    bool TypePlugins::CanOpen(const AssetInfo& asset, EditorContext& editor) const
    {
        const TypeInfo* type = editor.Session.GetTypes().Listed(asset.Type);
        const TypePlugin* plugin = type ? For(*type) : nullptr;

        return plugin && plugin->CanOpen(asset, editor);
    }

    void TypePlugins::Open(const AssetInfo& asset, EditorContext& editor) const
    {
        const TypeInfo* type = editor.Session.GetTypes().Listed(asset.Type);
        const TypePlugin* plugin = type ? For(*type) : nullptr;

        if (plugin && plugin->CanOpen(asset, editor))
            plugin->Open(asset, editor);
    }

    TextureHandle TypePlugins::Thumbnail(const AssetInfo& asset, EditorContext& editor) const
    {
        const TypeInfo* type = editor.Session.GetTypes().Listed(asset.Type);
        const TypePlugin* plugin = type ? For(*type) : nullptr;

        return plugin ? plugin->Thumbnail(asset, editor) : TextureHandle{};
    }

    bool TypePlugins::MakesFromDrop(const TypeInfo& assetType, const TypeRegistry& types) const
    {
        const TypeInfo* type = types.Listed(&assetType);
        const TypePlugin* plugin = type ? For(*type) : nullptr;

        return plugin && plugin->MakesFromDrop();
    }

    ConstEntity TypePlugins::MakeFromDrop(const AssetInfo& asset, EditorContext& editor, ConstEntity parent) const
    {
        const TypeInfo* type = editor.Session.GetTypes().Listed(asset.Type);
        const TypePlugin* plugin = type ? For(*type) : nullptr;

        return plugin && plugin->MakesFromDrop() ? plugin->MakeFromDrop(asset, editor, parent) : ConstEntity{};
    }
}
