#pragma once
#include <string>

#include <crimson/asset_manager/asset_manager.hpp>

#include "crimson_editor/editor_context.hpp"

namespace crimson::editor
{
    // What a field shows for an asset: "wood.mat", "None (Texture)", or "Missing: textures/a.png" for one that isn't there,
    // and "Missing: Stone (model.glb)" for a sub-asset. A sub-asset is called by its own name, and as "Stone (imported)"
    // among the fields of its source, where the source goes without saying.
    [[nodiscard]] std::string AssetFieldText(const AssetDatabase& assets, AssetID id, AssetType type, AssetID within = {});

    // What an asset field can be asked for besides its value
    struct AssetFieldOptions
    {
        // It can't be changed: it is greyed, takes no drop and has no picker, but clicking it still shows the asset
        bool ReadOnly = false;

        // The asset whose fields it is in, whose sub-assets it names without their source
        AssetID Within;
    };

    // An object field: the asset's icon or thumbnail, its name, then in muted text the source of a sub-asset, and a button
    // that opens the picker. Assets of the type can be dropped on it, and clicking the name shows the asset in the Assets
    // panel. Returns true when another was picked or dropped, even the one that an empty field shows. The picker's choice
    // arrives on the frame after it was made, when the field takes it. whenEmpty is what an empty field uses, which it shows
    // as it would a chosen one.
    bool AssetField(const char* id, EditorContext& context, AssetType type, AssetID& current, AssetID whenEmpty = {}, AssetFieldOptions options = {});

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
