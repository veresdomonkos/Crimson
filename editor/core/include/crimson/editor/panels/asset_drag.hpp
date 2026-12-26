#pragma once
#include <string>

#include <crimson/assets/asset_database.hpp>

#include "crimson/editor/panels/asset_look.hpp"
#include "crimson/editor/panels/asset_tiles.hpp"
#include "crimson/editor/ui/drag_drop.hpp"

namespace crimson::editor
{
    // What a field shows for the asset it refers to: its path, "None", or the path it had for one that is missing
    inline std::string AssetLabel(const AssetDatabase& assets, AssetID id)
    {
        if (const AssetInfo* info = assets.GetInfo(id))
            return info->Path;

        if (const MissingAsset* missing = assets.GetMissing(id))
            return "Missing: " + (missing->Path.empty() ? id.ToString() : missing->Path);

        return id ? "Missing" : "None";
    }

    namespace asset_drag
    {
        inline constexpr const char* kPayload = "CRIMSON_ASSET";

        // Makes the last item a drag source for the asset
        inline void DragFromLastItem(const TypeRegistry& types, const AssetInfo& info)
        {
            ui::drag_drop::Source(kPayload, info.Id, AssetFileName(info.Path), AssetIcon(types, info.Type), AssetColor(types, info.Type));
        }

        // Makes the last item accept dropped assets of a type. Returns the asset on the frame it is dropped. A caller that
        // draws the highlight itself passes DropLook::None.
        inline AssetID AcceptOnLastItem(const AssetDatabase& assets, const TypeInfo& type, ui::drag_drop::DropLook look = ui::drag_drop::DropLook::Default)
        {
            const auto dropped = ui::drag_drop::Accept<AssetID>(kPayload, [&](const AssetID& id)
            {
                const AssetInfo* info = assets.GetInfo(id);
                return info && info->Type == &type;
            }, look);

            return dropped.value_or(AssetID{});
        }

        // The highlight of a drop target with rounded corners, while an asset of the type is dragged over it. The default one is
        // square, which suits windows and rows, so a rounded target accepts with DropLook::None and draws this.
        inline void DrawDropHighlight(const AssetDatabase& assets, const TypeInfo& type, const ui::Rect& rect)
        {
            const auto dragged = ui::drag_drop::Dragged<AssetID>(kPayload);
            if (!dragged)
                return;

            const AssetInfo* info = assets.GetInfo(*dragged);
            if (info && info->Type == &type)
                ui::drag_drop::Highlight(rect);
        }

        // The same, for when the type is known when compiling
        template <typename T>
        TypedAssetID<T> AcceptOnLastItem(const AssetDatabase& assets)
        {
            return assets.As<T>(AcceptOnLastItem(assets, TypeOf<T>()));
        }
    }
}
