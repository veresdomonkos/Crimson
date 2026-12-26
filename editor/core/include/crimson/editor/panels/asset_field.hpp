#pragma once
#include <string>

#include <crimson/assets/asset_manager.hpp>

#include "crimson/editor/editor_context.hpp"

namespace crimson::editor
{
    // What a field shows for an asset: "wood", "None", or "Missing: textures/a.png" for one that isn't there, and
    // "Missing: Stone (model.glb)" for a sub-asset. A sub-asset is called by its own name, and the one that a field has of
    // itself, which an import made, "As imported".
    [[nodiscard]] std::string AssetFieldText(const AssetDatabase& assets, AssetID id, AssetID imported = {});

    // What an asset field can be asked for besides its value
    struct AssetFieldOptions
    {
        // What an import made for the field, which it has until another is picked
        AssetID Imported;
    };

    // An object field: the asset's icon or thumbnail, its name, and a button that opens the picker. Assets of the type can be dropped on it, and clicking the name shows the asset in the Assets
    // panel, also while the field is disabled. Returns true when another was picked or dropped, even the one that an
    // empty field shows. The picker's choice arrives on the frame after it was made, when the field takes it. whenEmpty
    // is what an empty field uses, which it shows as it would a chosen one.
    bool AssetField(const char* id, EditorContext& context, const TypeInfo& type, AssetID& current, AssetID whenEmpty = {}, AssetFieldOptions options = {});

    // The same, for when the type is known when compiling
    template <typename T>
    bool AssetField(const char* id, EditorContext& context, TypedAssetID<T>& current)
    {
        AssetID picked = current;
        if (!AssetField(id, context, TypeOf<T>(), picked))
            return false;

        current = context.Session.GetAssets().Database().As<T>(picked);
        return true;
    }
}
