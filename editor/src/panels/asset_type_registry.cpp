#include "crimson_editor/panels/asset_type_registry.hpp"

#include <algorithm>
#include <filesystem>

#include "crimson_editor/editor_context.hpp"
#include "crimson_editor/system_shell.hpp"
#include "crimson_editor/ui/editor_theme.hpp"
#include "crimson_editor/ui/icons.hpp"

namespace crimson::editor
{
    const EditorAssetType* AssetTypeRegistry::Find(AssetType type) const
    {
        const auto found = std::ranges::find(m_types, type, &EditorAssetType::Type);
        return found != m_types.end() ? &*found : nullptr;
    }

    const char* AssetTypeRegistry::IconOf(AssetType type) const
    {
        const EditorAssetType* found = Find(type);
        return found && found->Icon ? found->Icon : ui::icons::kFile;
    }

    ui::Color AssetTypeRegistry::ColorOf(AssetType type) const
    {
        const EditorAssetType* found = Find(type);
        return found ? found->Color : ui::theme::AssetOther;
    }

    std::unique_ptr<AssetView> AssetTypeRegistry::MakeView(const AssetDatabase& assets, AssetID id) const
    {
        const AssetInfo* info = assets.GetInfo(id);
        const EditorAssetType* found = info ? Find(info->Type) : nullptr;
        return found && found->MakeView ? found->MakeView(assets, id) : nullptr;
    }

    void OpenOutside(EditorContext& context, AssetID id)
    {
        const std::filesystem::path file = context.Session.GetAssets().Database().GetFilePath(id);
        if (!file.empty())
            shell::OpenInDefaultApp(file);
    }
}
