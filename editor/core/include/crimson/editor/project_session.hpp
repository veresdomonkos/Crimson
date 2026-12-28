#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <vector>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/core/window_input.hpp>
#include <crimson/core/window.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/scene/project/project.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/scene/project/project_settings.hpp>
#include <crimson/scene/entity.hpp>

#include "crimson/editor/asset_editor.hpp"
#include "crimson/editor/edit_history.hpp"
#include "crimson/editor/editor_scene.hpp"
#include "crimson/editor/play_mode.hpp"
#include "crimson/editor/recent_projects.hpp"
#include "crimson/editor/recovery_files.hpp"
#include "crimson/editor/scene_editor.hpp"
#include "crimson/editor/selection.hpp"

namespace crimson::editor
{
    // The open project's document: its assets, the open scene, the editors that change them, undo, what is selected, and what
    // to do about the scene file and its recovery copy. It has no window, renderer or UI, which draw it and ask it what to do.
    // What it gives of the scene and the assets can only be read, as every change goes through an editor, for it to be undone.
    //
    // The open scene is a live copy of its scene asset, which only saving changes. What is unsaved only the history knows
    // (EditHistory), which the session tells what was saved, and what was done with a file that changed.
    //
    // While the game plays, the scene that is shown is the running copy of the open one. It has no undo, and Stop throws it
    // away. Everything else is about the open scene and the assets as always.
    class ProjectSession
    {
    public:
        // How often unsaved changes are copied
        static constexpr float kRecoverySeconds = 30.0f;

        // Opens the scene it had open last, or the first there is, or makes one. isEditing says whether a field, the
        // gizmo, the picker or anything else is in the middle of a change, which is one step once it is let go. It
        // is asked when that has to be known, in Update and when undoing and redoing. The engine's own files are in
        // engineResources, which must outlive the session.
        ProjectSession(Project project, std::span<const EmbeddedFile> engineResources, RecentProjects& recents, const Window& window,
                       std::function<bool()> isEditing);

        ProjectSession(const ProjectSession&) = delete;
        ProjectSession& operator=(const ProjectSession&) = delete;

        [[nodiscard]] const Project& GetProject() const { return m_project; }
        [[nodiscard]] const AssetManager& GetAssets() const { return m_runtime.Assets(); }
        [[nodiscard]] AssetEditor& GetAssetEditor() { return m_assetEditor; }
        [[nodiscard]] TypeRegistry& GetTypes() { return m_runtime.Types(); }
        [[nodiscard]] const TypeRegistry& GetTypes() const { return m_runtime.Types(); }

        // The scene that is shown: the open one, or an empty one if there is none, and while playing the running one. Each
        // is always the same object, which another scene is opened into.
        [[nodiscard]] const Scene& GetScene() const { return m_shown->Content; }
        [[nodiscard]] SceneEditor& GetSceneEditor() { return m_shown->Editor; }
        [[nodiscard]] const SceneEditor& GetSceneEditor() const { return m_shown->Editor; }
        [[nodiscard]] const SceneSettings& GetSettings() const { return m_shown->Content.GetSettings(); }

        // Where new entities go, and what the Hierarchy and the entity picker start from (EditorScene)
        [[nodiscard]] ConstEntity GetTop() const { return m_shown->Top(); }
        [[nodiscard]] std::vector<ConstEntity> GetListed() const { return m_shown->Listed(); }

        // Starts or stops the game on the next Update at which nothing is being edited
        void SetPlaying(bool playing) { m_wantsPlaying = playing; }

        void SetPaused(bool paused) { m_play.SetPaused(paused); }
        void Step() { m_play.Step(); }

        // Runs a frame of the game with the input it gets, if one is playing
        void RunGame(float deltaTime, const WindowInput& input) { m_play.Update(deltaTime, input); }

        [[nodiscard]] const PlayMode& GetPlayMode() const { return m_play; }

        // The running game, or null. It can be given systems and services, but only the session starts and stops it.
        [[nodiscard]] Game* GetGame() { return m_play.GetGame(); }

        [[nodiscard]] const EditHistory& GetHistory() const { return m_history; }

        // The project's settings, which are not the ones of the scene the editor opens. A reference keeps its asset when
        // that moves, and stays as a missing one when its asset is gone, like any reference in an asset file. Setting
        // writes project.crimson, and keeps the old ones if that fails. It can be undone.
        [[nodiscard]] const ProjectSettings& GetProjectSettings() const { return m_projectSettings; }
        void SetProjectSettings(const ProjectSettings& settings);

        // The file of the scene. Invalid if the scene couldn't be loaded, and then there is nothing to save to.
        [[nodiscard]] SceneID GetSceneAsset() const { return m_sceneAsset; }

        // Whether the scene was changed since it was saved, as the history says
        [[nodiscard]] bool IsSceneChanged() const { return m_sceneAsset && m_history.IsUnsaved(m_sceneAsset); }

        // Whether the asset was changed since it was saved, as the history says
        [[nodiscard]] bool IsUnsaved(AssetID id) const { return m_history.IsUnsaved(id); }

        // What is unsaved besides the open scene, whose asset is as its file says until it is saved
        [[nodiscard]] std::vector<AssetID> UnsavedAssets() const;

        // One thing is selected at a time: an entity or an asset, and selecting one clears the other. An asset that is
        // selected is loaded, to be shown.
        [[nodiscard]] ConstEntity GetSelected() const { return m_selection.GetEntity(); }
        [[nodiscard]] AssetID GetSelectedAsset() const { return m_selection.GetAsset(); }
        void SelectEntity(ConstEntity entity) { m_selection.Select(entity); }
        void SelectAsset(AssetID asset);

        // Carries out what was asked for, so call it between frames. What was edited since the last call is a step, unless
        // something is still being edited. Copies the unsaved scene for recovery on a timer.
        void Update(float deltaTime);

        // Saves every unsaved asset and the scene
        bool SaveAll();

        // Saves one asset, which is imported again if what it is imported with was changed
        bool Save(AssetID id);

        // Go back to before the last edit, or forward again, after ending the one being recorded. Not while something
        // is being edited, like a field being dragged.
        void Undo();
        void Redo();

        // Replaces the scene with that one on the next Update, after asking about unsaved changes
        void OpenScene(SceneID id);

        // Imports again the assets whose files changed, except those with unsaved changes. The open scene is shown as its file
        // says then. With unsaved changes in it, it is left as it is until they are answered with the two below.
        void ReimportChanged();

        // Whether the open scene's file changed under its unsaved changes, and whether to keep them isn't answered
        [[nodiscard]] bool IsReloadPending() const { return m_reloadPending; }

        // Opens the scene again from its asset, which loses what was changed in it, and is its new saved state
        void ReloadScene();

        // Keeps the changes, which the next save writes over the file. The scene stays changed, whatever undo goes back to.
        void KeepSceneEdits();

        // Runs proceed at once if nothing is unsaved. Otherwise the close is pending until one of the three below answers it.
        void RequestClose(std::function<void()> proceed);
        [[nodiscard]] bool IsClosePending() const { return static_cast<bool>(m_closeAction); }

        // Returns whether it saved, as it stays pending if it didn't
        bool SaveAllAndClose();
        void DiscardAllAndClose();
        void CancelClose();

        // The copy of the open scene's unsaved changes, kept in case the editor doesn't close normally. When the one
        // that is being asked about was written, empty if there is none.
        [[nodiscard]] const std::optional<std::filesystem::file_time_type>& GetOfferedRecovery() const { return m_offeredRecovery; }

        // What the timer does
        void WriteRecovery();

        // Restoring happens on the next Update, as it changes what is drawn
        void RestoreRecovery();
        void DiscardRecovery();

        // How many assets the scene that was shown last is missing, once
        [[nodiscard]] size_t TakeMissingAssets();
    private:
        // After assets are gone, so nothing keeps using them
        void ForgetAssets(std::span<const AssetID> removed);

        // After assets were imported again from their files
        void AssetsReimported(std::span<const AssetID> ids);

        // The preferred one if it exists, then the first there is, and if there are none it makes one
        [[nodiscard]] SceneID ChooseScene(AssetID preferred);
        void LoadScene(SceneID id);

        // Another scene to be seen and edited, with the same entity selected
        void Show(EditorScene& scene);

        void Play();
        void Stop();
        void DoRestoreRecovery();

        // What opening a scene and putting another content in the open one both need: what it refers to is loaded and
        // counted, it is opened with its instances expanded, and the history starts over. matchesFile says
        // whether the content is as the file is, which a restored copy isn't.
        void ShowScene(const SceneAsset& content, SceneID id, bool matchesFile);

        // Loads what the open scene refers to, for what a step that is undone or redone, or an asset that came back, makes it
        // refer to besides what was loaded for it
        void LoadSceneReferences();

        // Reads the settings from the project file, and writes them back if what they point to changed
        void ReadProjectSettings();

        // Puts them in place and writes them. Returns false, with the old ones back, if the project file can't be written.
        bool ApplyProjectSettings(const ProjectSettings& settings);

        // Logs if the project file can't be written
        bool SaveProjectSettings();

        // Asks what to do with the scene's copy if it is newer than the scene's file, and deletes it if it isn't
        void OfferRecovery(SceneID id);
        // Deletes the open scene's copy if this session wrote or restored it
        void ForgetRecovery();


        // Declared so that whatever uses something is destroyed before it
        Project m_project;
        RecentProjects& m_recents;
        std::function<bool()> m_isEditing;
        RecoveryFiles m_recovery;

        ProjectRuntime m_runtime;

        Selection m_selection;
        EditHistory m_history;

        // The open scene, which is empty while there is none
        EditorScene m_open;

        // After the assets and what is selected, which the running scene uses, so the game ends first
        PlayMode m_play;
        EditorScene* m_shown = &m_open;
        AssetEditor m_assetEditor;

        SceneID m_sceneAsset;

        // The position of the history the open scene's copy was written at, if this session wrote or restored it
        std::optional<uint64_t> m_recoveryAt;
        std::optional<std::filesystem::file_time_type> m_offeredRecovery;

        // What to do once the unsaved changes are answered, empty while nothing is asked
        std::function<void()> m_closeAction;

        std::optional<SceneID> m_sceneToLoad;
        bool m_wantsPlaying = false;
        bool m_restoreRecovery = false;
        bool m_reloadPending = false;

        size_t m_missingAssets = 0;
        uint64_t m_seenAssetsVersion = 0;
        ProjectSettings m_projectSettings;

        float m_sinceRecovery = 0.0f;
    };
}
