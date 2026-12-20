#pragma once
#include <array>
#include <filesystem>
#include <functional>
#include <span>
#include <utility>
#include <vector>

#include <crimson/assets/asset_manager.hpp>

#include "crimson/editor/asset_thumbnails.hpp"
#include "crimson/editor/project_session.hpp"
#include "crimson/editor/panels/asset_picker.hpp"

namespace crimson::editor
{
    class TypePlugins;

    // What the panels share
    struct EditorContext
    {
        // The open project's document: everything panels read and change goes through it
        ProjectSession& Session;
        AssetThumbnails& Thumbnails;

        // The custom editor code of the types that have some, which everything that is drawn from a type's registration asks
        const TypePlugins& Plugins;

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

        // Imports the asset again from its file, which records the sub-assets it makes. Runs after the frame (Deferred),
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

        // Applies the settings to the source, which is an edit of it that imports it again with them. Runs after the frame
        // as Reimport does.
        void ApplyImportSettings(AssetID id, AnyValue settings)
        {
            Deferred.emplace_back([this, id, settings = std::move(settings)]
            {
                if (!Session.GetAssets().Database().GetInfo(id))
                    return;

                Thumbnails.Release(id);
                Session.GetAssets().PatchSettings(id, [&](MutAnyPtr applied) { settings.View().Type()->Value->Assign(applied, settings.View()); });
                Session.GetHistory().Label("Apply Import Settings");
                Session.MarkEdited();
            });
        }
    };
}
