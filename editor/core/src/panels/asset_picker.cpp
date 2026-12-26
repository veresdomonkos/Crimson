#include "crimson/editor/panels/asset_picker.hpp"

#include <algorithm>
#include <filesystem>
#include <string>
#include <tuple>

#include <crimson/core/lowercase.hpp>

#include <crimson/assets/material.hpp>
#include <crimson/assets/texture.hpp>

#include "crimson/editor/inspector/type_plugin.hpp"
#include "crimson/editor/panels/asset_look.hpp"
#include "crimson/editor/panels/asset_tiles.hpp"

namespace crimson::editor::asset_picker
{
    std::vector<PickerEntry> Entries(const TypeRegistry& types, std::vector<const AssetInfo*> assets)
    {
        std::erase_if(assets, [](const AssetInfo* info) { return IsInternal(*info); });

        // The same name in several models keeps to an order
        std::ranges::stable_sort(assets, {}, [](const AssetInfo* info)
        {
            return std::tuple(info->ReadOnly, Lowercase(AssetDisplayName(*info)), Lowercase(AssetSourceName(*info)));
        });

        std::vector<PickerEntry> entries{ PickerEntry{ .Key = AssetID{}, .Name = "None", .Unsearched = true } };

        for (const AssetInfo* info : assets)
        {
            // Where it is from: the engine, the file that made it, or the folder it is in
            std::string from = info->ReadOnly ? "Engine" : info->IsSubAsset() ? AssetSourceName(*info)
                                                          : std::filesystem::path(info->Path).parent_path().filename().string();

            entries.push_back({
                .Key = info->Id,
                .Name = AssetReferenceName(*info),
                .Within = from,
                .Context = from,
                .Tooltip = AssetTooltip(*info),
                .Icon = AssetIcon(types, info->Type),
                .IconColor = AssetColor(types, info->Type),
                .Apart = info->ReadOnly });
        }

        return entries;
    }

    PickerContent Content(EditorContext& context, const TypeInfo& type, AssetID imported)
    {
        const AssetDatabase& assets = context.Session.GetAssets().Database();

        std::vector<PickerEntry> entries = Entries(assets.Types(), assets.List(type));

        // First the way back to what the import made
        if (const AssetInfo* own = assets.GetInfo(imported))
        {
            entries.insert(entries.begin(), { .Key = imported, .Name = "As imported", .Tooltip = AssetTooltip(*own),
                .Icon = AssetIcon(assets.Types(), own->Type), .IconColor = AssetColor(assets.Types(), own->Type), .Unsearched = true });
        }

        return {
            .Kind = type.Name,
            .Entries = std::move(entries),
            .Picture = [&context](const PickerEntry& entry)
            {
                const AssetInfo* info = context.Session.GetAssets().Database().GetInfo(std::get<AssetID>(entry.Key));
                return info ? context.Plugins.Thumbnail(*info, context) : TextureHandle{};
            },
            .StartsAsPictures = &type == &TypeOf<Material>() || &type == &TypeOf<Texture>() };
    }
}
