#pragma once
#include <filesystem>
#include <functional>
#include <utility>
#include <vector>

#include <crimson/assets/asset_manager.hpp>

#include "crimson/editor/asset_thumbnails.hpp"
#include "crimson/editor/project_session.hpp"
#include "crimson/editor/panels/picker_window.hpp"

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

        // Opens a code file, such as a shader, in the External Script Editor from the preferences
        std::function<void(const std::filesystem::path&)> OpenCodeFile;

        // What is dragged with the gizmo or a handle is one step once this goes back to false. The Scene view sets it on each
        // frame it is dragged.
        bool GizmoInUse = false;

        // The one picker that can be open: fields open it and take what it chose the next frame
        PickerWindow Picker;

        // Called by a field to show an asset in the Assets panel
        std::function<void(AssetID)> ShowAsset;

        // The same for an entity, in the Hierarchy
        std::function<void(ConstEntity)> ShowEntity;

        // Opens the Input page of the Project Settings at an action, or at its start for none
        std::function<void(ActionID)> ShowAction;

        // Moves the Scene view's camera to look at an entity
        std::function<void(ConstEntity)> FocusEntity;

        // Panels draw in the middle of a frame, when GPU resources can't change. These run right after it.
        std::vector<std::function<void()>> Deferred;

        // Imports the asset again from its file, which records the sub-assets it makes. Runs after the frame (Deferred).
        // A texture's thumbnail follows it.
        void Reimport(AssetID id)
        {
            Deferred.emplace_back([this, id] { Session.GetAssetEditor().Reimport(id); });
        }

        // Applies the settings to the source, which is an edit of it that imports it again with them. Runs after the frame
        // as Reimport does.
        void ApplyImportSettings(AssetID id, AnyValue settings)
        {
            Deferred.emplace_back([this, id, settings = std::move(settings)]
            {
                Session.GetAssetEditor().EditSettings(id, [&](MutAnyPtr applied) { settings.Type()->Object.Assign(applied, settings.View()); });
            });
        }
    };
}
