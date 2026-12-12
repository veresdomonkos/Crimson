#pragma once
#include <string>

#include <crimson/asset_manager/asset_manager.hpp>

#include "crimson_editor/editor_context.hpp"

namespace crimson::editor
{
    // What a field shows for an asset: "wood.mat", "None (Texture)", or "Missing: textures/a.png" for one that isn't there
    [[nodiscard]] std::string AssetFieldText(const AssetDatabase& assets, AssetID id, AssetType type);

    // An object field: the asset's icon or thumbnail, its name, and a button that opens the picker. Assets of the type can
    // be dropped on it, and clicking the name shows the asset in the Assets panel. Returns true when another was picked
    // or dropped, even the one that an empty field shows. The picker's choice arrives on the frame after it was made, when the
    // field takes it. whenEmpty is what an empty field uses, which it shows in its place, as it isn't chosen. In a Disabled
    // scope it is drawn as ReadOnlyAssetField is.
    bool AssetField(const char* id, EditorContext& context, AssetType type, AssetID& current, AssetID whenEmpty = {});

    // The same field for a reference that can't be changed, such as a companion an import made: greyed, with nothing to pick
    // or drop, and clicking it shows the asset as the other does
    void ReadOnlyAssetField(const char* id, EditorContext& context, AssetType type, AssetID shown);

    // The same, for when the type is known when compiling
    template <typename T>
    bool AssetField(const char* id, EditorContext& context, TypedAssetID<T>& current)
    {
        AssetID picked = current;
        if (!AssetField(id, context, AssetType::Of<T>(), picked))
            return false;

        current = context.Session.GetAssets().Database().As<T>(picked);
        return true;
    }
}
