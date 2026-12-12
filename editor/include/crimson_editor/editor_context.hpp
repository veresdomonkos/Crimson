#pragma once
#include <array>
#include <filesystem>
#include <functional>
#include <span>
#include <utility>
#include <vector>

#include <crimson/asset_manager/asset_manager.hpp>

#include "crimson_editor/asset_thumbnails.hpp"
#include "crimson_editor/project_session.hpp"
#include "crimson_editor/panels/asset_picker.hpp"
#include "crimson_editor/panels/asset_type_registry.hpp"

namespace crimson::editor
{
    // What the panels share
    struct EditorContext
    {
        // The open project's document: everything panels read and change goes through it
        ProjectSession& Session;
        AssetThumbnails& Thumbnails;

        // What the editor knows about each type of asset, which everything that would switch on the type asks instead
        const AssetTypeRegistry& AssetTypes = EditorAssetTypes();

        // Call after assets are gone, so nothing keeps using them
        std::function<void(std::span<const AssetID>)> OnAssetsRemoved;

        // Opens a code file, such as a shader, in the External Script Editor from the preferences
        std::function<void(const std::filesystem::path&)> OpenCodeFile;

        // An edit is a step once it is done: a field's when it stops being active, the gizmo's when this goes back to
        // false. The Scene view sets it on each frame the gizmo is dragged.
        bool GizmoInUse = false;

        // The one picker that can be open: fields open it and take what it chose the next frame
        AssetPicker Picker;

        // Called by a field to show an asset in the Assets panel
        std::function<void(AssetID)> ShowAsset;

        // Panels draw in the middle of a frame, when GPU resources can't change. These run right after it.
        std::vector<std::function<void()>> Deferred;

        // Imports the asset again from its file, and makes the companions it didn't have. Runs after the frame (Deferred),
        // and lets go of a texture's thumbnail first, as its handle is about to stop working.
        void Reimport(AssetID id)
        {
            Deferred.emplace_back([this, id]
            {
                AssetManager& assets = Session.GetAssets();
                if (!assets.Database().GetInfo(id))
                    return;

                Thumbnails.Release(id);
                assets.Reimport(id);

                const std::array reimported = { id };
                Session.AssetsReimported(reimported);
            });
        }

        // Saves what the asset is imported with, which is an edit of it, and imports it again with that. Runs after the
        // frame as Reimport does.
        void ApplyImportSettings(AssetID id)
        {
            Deferred.emplace_back([this, id]
            {
                if (!Session.GetAssets().Database().GetInfo(id))
                    return;

                Thumbnails.Release(id);
                Session.Save(id);
            });
        }
    };
}
