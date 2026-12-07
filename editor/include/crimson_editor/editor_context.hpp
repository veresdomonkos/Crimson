#pragma once
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include <crimson/asset_manager/asset_manager.hpp>

#include "crimson_editor/asset_thumbnails.hpp"
#include "crimson_editor/project_session.hpp"
#include "crimson_editor/panels/asset_picker.hpp"

namespace crimson::editor
{
    // What the panels share
    struct EditorContext
    {
        // The open project's document: everything panels read and change goes through it
        ProjectSession& Session;
        AssetThumbnails& Thumbnails;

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

        // Imports the asset again from its file with the given settings, or the ones it has, and makes the companions it
        // didn't have. Runs after the frame (Deferred), and lets go of a texture's thumbnail first, as its handle is about
        // to stop working.
        void Reimport(AssetID id, std::optional<nlohmann::json> settings = std::nullopt)
        {
            Deferred.emplace_back([this, id, settings = std::move(settings)]
            {
                AssetManager& assets = Session.GetAssets();
                const AssetInfo* info = assets.Database().GetInfo(id);
                if (!info)
                    return;

                Thumbnails.Release(id);
                assets.Reimport(id, settings ? *settings : info->Settings);
            });
        }
    };
}
