#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <unordered_map>

#include <crimson/asset_manager/asset_manager.hpp>
#include <crimson/asset_manager/assets/scene.hpp>
#include <crimson/project/project.hpp>
#include <crimson/project/project_runtime.hpp>
#include <crimson/project/project_settings.hpp>
#include <crimson/scene/entity.hpp>

#include "crimson_editor/asset_edits.hpp"
#include "crimson_editor/edit_history.hpp"
#include "crimson_editor/recent_projects.hpp"
#include "crimson_editor/recovery_files.hpp"
#include "crimson_editor/scene_edits.hpp"

namespace crimson::editor
{
    // The open project's document: its assets and their edits, the scene and its edits, undo, what is selected, and what
    // to do about the scene file and its recovery copy. It has no window, renderer or UI, which draw it and ask it what to do.
    //
    // The open scene is the asset manager's, changed in place. What is unsaved is a mark the manager keeps for each asset,
    // which an edit sets and saving or importing again clears, and undoing back to the step it was saved at clears too: the
    // session remembers the history's position of each asset's last save.
    class ProjectSession
    {
    public:
        // How often what was changed is a step even if nothing ended one, and how often unsaved changes are copied
        static constexpr float kCommitSeconds = 0.25f;
        static constexpr float kRecoverySeconds = 30.0f;

        // Opens the scene it had open last, or the first there is, or makes one. isEditing says whether a field, the
        // gizmo, the asset picker or anything else is in the middle of a change, which is one step once it is done. It
        // is asked when that has to be known, in Update and when undoing and redoing.
        ProjectSession(Project project, RecentProjects& recents, std::function<bool()> isEditing);

        ProjectSession(const ProjectSession&) = delete;
        ProjectSession& operator=(const ProjectSession&) = delete;

        [[nodiscard]] const Project& GetProject() const { return m_project; }
        [[nodiscard]] AssetManager& GetAssets() { return m_runtime.Assets(); }
        [[nodiscard]] TypeRegistry& GetTypes() { return m_runtime.Types(); }
        [[nodiscard]] const TypeRegistry& GetTypes() const { return m_runtime.Types(); }
        [[nodiscard]] AssetEdits& GetAssetEdits() { return m_assetEdits; }

        // The open scene, or an empty one if there is none. The scene is an asset of the manager and so is where it is,
        // but another one is shown when a scene is opened.
        [[nodiscard]] Scene& GetScene() { return *m_scene; }
        [[nodiscard]] SceneSettings& GetSettings() { return m_scene->Settings; }

        // For undo of the scene: record an entity before changing it, or after creating it. The selected one is recorded already.
        [[nodiscard]] SceneEdits& GetSceneEdits() { return m_sceneEdits; }
        [[nodiscard]] EditHistory& GetHistory() { return m_history; }

        // The project's settings, which are not the ones of the scene the editor opens. A reference keeps its asset when
        // that moves, and stays as a missing one when its asset is gone, like any reference in an asset file. Setting
        // writes project.crimson, and keeps the old ones if that fails.
        [[nodiscard]] const ProjectSettings& GetProjectSettings() const { return m_projectSettings; }
        void SetProjectSettings(const ProjectSettings& settings);

        // The file of the scene. Invalid if the scene couldn't be loaded, and then there is nothing to save to.
        [[nodiscard]] SceneID GetSceneAsset() const { return m_sceneAsset; }

        // Whether the scene was changed since it was saved, as the manager's mark says
        [[nodiscard]] bool IsSceneChanged() const { return m_sceneAsset && m_runtime.Assets().IsUnsaved(m_sceneAsset); }

        // One thing is selected at a time: an entity or an asset, and selecting one clears the other. An asset that is
        // selected is loaded, to be shown.
        [[nodiscard]] Entity GetSelected() const { return m_selected; }
        [[nodiscard]] AssetID GetSelectedAsset() const { return m_selectedAsset; }
        void SelectEntity(Entity entity);
        void SelectAsset(AssetID asset);

        // After an edit done at once rather than with a field, like from a menu or a key, or deferred work that ran. It is
        // a step on the next Update, once nothing is being edited.
        void MarkEdited() { m_edited = true; }

        // Carries out what was asked for, so call it between frames. Ends steps on a timer, and copies the unsaved
        // scene for recovery on another.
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

        // Call after assets are gone, so nothing keeps using them
        void ForgetAssets(std::span<const AssetID> removed);

        // Call after assets were imported again from their files, so the scene is shown as the file says if it is one
        void AssetsReimported(std::span<const AssetID> ids);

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
        // The preferred one if it exists, then the first there is, and if there are none it makes one
        [[nodiscard]] SceneID ChooseScene(AssetID preferred);
        void LoadScene(SceneID id);
        void DoRestoreRecovery();

        // What opening a scene and putting another content in the open one both need once it is in the asset: its
        // instances are expanded, the edits and the history start over, and what it refers to is counted and loaded.
        // matchesFile says whether it is as its file is, which a restored copy isn't.
        void ShowScene(Scene& scene, SceneID id, bool matchesFile);

        // Reads the settings from the project file, and writes them back if what they point to changed
        void ReadProjectSettings();

        // Logs if the project file can't be written
        bool SaveProjectSettings();

        // Asks what to do with the scene's copy if it is newer than the scene's file, and deletes it if it isn't
        void OfferRecovery(SceneID id);
        // Deletes the open scene's copy if this session wrote or restored it
        void ForgetRecovery();

        // Records what the Inspector, the gizmo and Scene Settings may change, while nothing is
        void RecordWatched();

        // Ends the step that was being recorded, which is kept if anything changed, and loads what the scene refers to
        // that it didn't before
        bool Commit();

        // Points what the history and the selection refer to at what replaced it, like the file a sub-asset was extracted to.
        // The manager did the same for what it holds, and this is done before a step is made or undone, so none takes the
        // change as an edit or brings back the old reference.
        void FollowRetargeted();

        // After a step was undone or redone
        void FinishUndoRedo(bool applied);
    private:
        // Declared so that whatever uses something is destroyed before it
        Project m_project;
        RecentProjects& m_recents;
        std::function<bool()> m_isEditing;
        RecoveryFiles m_recovery;

        ProjectRuntime m_runtime;
        AssetEdits m_assetEdits;

        // What is shown while no scene is open, and the open scene, which the manager has
        Scene m_emptyScene;
        Scene* m_scene = &m_emptyScene;
        SceneEdits m_sceneEdits;

        // After everything it takes changes from, as it and its changes refer to them
        EditHistory m_history;

        Entity m_selected;
        AssetID m_selectedAsset;

        SceneID m_sceneAsset;

        // The history's position each asset was last as its file says, for it to be as saved again when undo or redo comes
        // back to it. An asset that is unsaved and has none gets the position it is at, as it was saved then.
        std::unordered_map<AssetID, uint64_t> m_savedAt;

        // The position of the history the open scene's copy was written at, if this session wrote or restored it
        std::optional<uint64_t> m_recoveryAt;
        std::optional<std::filesystem::file_time_type> m_offeredRecovery;

        // What to do once the unsaved changes are answered, empty while nothing is asked
        std::function<void()> m_closeAction;

        std::optional<SceneID> m_sceneToLoad;
        bool m_restoreRecovery = false;

        bool m_wasEditing = false;
        bool m_editEnded = false; // editing stopped on the frame before
        bool m_edited = false;

        size_t m_missingAssets = 0;
        uint64_t m_seenAssetsVersion = 0;
        ProjectSettings m_projectSettings;

        float m_sinceCommit = 0.0f;
        float m_sinceRecovery = 0.0f;
    };
}
