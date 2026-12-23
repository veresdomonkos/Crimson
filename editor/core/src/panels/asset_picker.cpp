#include "crimson/editor/panels/asset_picker.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <tuple>

#include "crimson/editor/inspector/type_plugin.hpp"
#include "crimson/editor/panels/asset_look.hpp"
#include "crimson/editor/panels/asset_tiles.hpp"

namespace crimson::editor::asset_picker
{
    static std::string Lowered(std::string text)
    {
        std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return text;
    }

    std::vector<PickerEntry> Entries(const TypeRegistry& types, std::vector<const AssetInfo*> assets)
    {
        std::erase_if(assets, [](const AssetInfo* info) { return IsInternal(*info); });

        // The same name in several models keeps to an order
        std::ranges::stable_sort(assets, {}, [](const AssetInfo* info)
        {
            return std::tuple(info->ReadOnly, Lowered(AssetDisplayName(*info)), Lowered(AssetSourceName(*info)));
        });

        std::vector<PickerEntry> entries{ PickerEntry{ .Key = AssetID{}, .Name = "None" } };

        for (const AssetInfo* info : assets)
        {
            const std::string source = AssetSourceName(*info);

            entries.push_back({
                .Key = info->Id,
                .Name = AssetDisplayName(*info),
                .Within = source,
                .Context = info->ReadOnly ? "Engine" : source,
                .Tooltip = AssetTooltip(*info),
                .Icon = AssetIcon(types, info->Type),
                .IconColor = AssetColor(types, info->Type) });
        }

        return entries;
    }

    PickerContent Content(EditorContext& context, const TypeInfo& type)
    {
        return {
            .Title = "Select " + type.Name,
            .Entries = [&context, &type]
            {
                const AssetDatabase& assets = context.Session.GetAssets().Database();
                return Entries(assets.Types(), assets.List(type));
            },
            .Picture = [&context](const PickerEntry& entry)
            {
                const AssetInfo* info = context.Session.GetAssets().Database().GetInfo(std::get<AssetID>(entry.Key));
                return info ? context.Plugins.Thumbnail(*info, context) : TextureHandle{};
            } };
    }
}
