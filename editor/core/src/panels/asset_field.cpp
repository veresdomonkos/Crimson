#include "crimson/editor/panels/asset_field.hpp"

#include <optional>
#include <variant>

#include "crimson/editor/inspector/type_plugin.hpp"
#include "crimson/editor/panels/asset_drag.hpp"
#include "crimson/editor/panels/asset_look.hpp"
#include "crimson/editor/panels/asset_picker.hpp"
#include "crimson/editor/panels/asset_tiles.hpp"
#include "crimson/editor/panels/reference_field.hpp"
#include "crimson/editor/ui/layout.hpp"

namespace crimson::editor
{
    std::string AssetFieldText(const AssetDatabase& assets, AssetID id, const TypeInfo& type, AssetID within)
    {
        if (const AssetInfo* info = assets.GetInfo(id))
        {
            // Among its source's own fields the sub-asset that is the source's own import is said to be so
            if (within && info->Source == within)
                return info->SubName + " (imported)";

            return AssetDisplayName(*info);
        }

        if (const MissingAsset* missing = assets.GetMissing(id))
        {
            if (missing->Path.empty())
                return "Missing: " + id.ToString();

            // A sub-asset's path is its source's, then '#' and its name. Only the path is kept, so a name with a '#'
            // reads right and a source file with one doesn't.
            const size_t hash = missing->Path.find('#');
            if (hash == std::string::npos)
                return "Missing: " + missing->Path;

            return "Missing: " + missing->Path.substr(hash + 1) + " (" + missing->Path.substr(0, hash) + ")";
        }

        return id ? "Missing" : "None (" + type.Name + ")";
    }

    bool AssetField(const char* id, EditorContext& context, const TypeInfo& type, AssetID& current, AssetID whenEmpty, AssetFieldOptions options)
    {
        const AssetDatabase& assets = context.Session.GetAssets().Database();
        const ReferenceFrame frame(id, options.ReadOnly);

        const AssetID dropped = options.ReadOnly ? AssetID{} : asset_drag::AcceptOnLastItem(assets, type, ui::drag_drop::DropLook::None);

        // What it shows, which is what an empty one uses if it says so. Choices are compared with what is stored.
        const bool showsFallback = !current && whenEmpty;
        const AssetID shown = showsFallback ? whenEmpty : current;
        const AssetInfo* info = assets.GetInfo(shown);

        if (frame.NameClicked() && shown)
            context.ShowAsset(shown);

        ReferenceLook look{
            .Icon = AssetIcon(assets.Types(), &type),
            .IconColor = AssetColor(assets.Types(), &type),
            // Not for a missing one, as the empty thumbnail would be kept after the file is back
            .Picture = info ? context.Plugins.Thumbnail(*info, context) : TextureHandle{},
            .Text = AssetFieldText(assets, shown, type, options.Within),
            .Missing = assets.IsMissing(shown),
            .Picking = context.Picker.IsOpenFor(frame.Owner()) };

        // Where a sub-asset is from, unless the field is among its source's own
        if (info && info->IsSubAsset() && !(options.Within && info->Source == options.Within))
            look.Context = AssetSourceName(*info);

        if (look.Missing)
            look.Tooltip = "The file isn't there. The reference is kept, and works again once it is back.";
        else if (showsFallback)
            look.Tooltip = "Empty, so it uses " + (info ? AssetTooltip(*info) : std::string("nothing"));
        else if (info)
            look.Tooltip = AssetTooltip(*info);

        if (frame.Draw(look))
            context.Picker.Open(frame.Owner(), asset_picker::Content(context, type), shown, frame.Below());

        if (!options.ReadOnly)
            asset_drag::DrawDropHighlight(assets, type, frame.Bounds(), ui::FrameRounding());

        bool changed = false;

        if (dropped && dropped != current)
        {
            current = dropped;
            changed = true;
        }

        if (const std::optional<PickerKey> picked = context.Picker.TakeChoice(frame.Owner()); picked && std::get<AssetID>(*picked) != current)
        {
            current = std::get<AssetID>(*picked);
            changed = true;
        }

        return changed;
    }
}
