#include "crimson/editor/project_session.hpp"

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <vector>

#include <crimson/core/log.hpp>
#include <crimson/physics/native_behaviours.hpp>
#include <crimson/scene/scene_file.hpp>
#include <crimson/scene/scene_instances.hpp>

namespace crimson::editor
{
    namespace
    {
        // The only part of the recovery files that knows they are scenes
        std::string RecoveryName(SceneID id)
        {
            return id.ToString() + ".scene";
        }

        // The references in a scene to assets that aren't there, not counting what's inside its instances
        size_t CountMissing(const SceneAsset& content, const AssetManager& assets)
        {
            size_t missing = 0;

            assets.ForEachReference(ConstAnyPtr(&content), [&](AssetID id) { missing += assets.Database().IsMissing(id); });
            return missing;
        }

        class ProjectSettingsChange final : public EditChange
        {
        public:
            using Apply = std::function<bool(const ProjectSettings&)>;

            ProjectSettingsChange(Apply apply, ProjectSettings before, ProjectSettings after)
                : m_apply(std::move(apply)), m_before(std::move(before)), m_after(std::move(after)) {}

            bool Undo() override { return m_apply(m_before); }
            bool Redo() override { return m_apply(m_after); }

            bool Merge(EditChange& later) override
            {
                auto* same = dynamic_cast<ProjectSettingsChange*>(&later);
                if (!same)
                    return false;

                m_after = std::move(same->m_after);
                return true;
            }

            bool SetsValue() const override { return true; }
            bool IsNoOp() const override { return m_before == m_after; }

            // The project file is written at once, so nothing of it is ever unsaved
            AssetID Document() const override { return {}; }
        private:
            Apply m_apply;
            ProjectSettings m_before;
            ProjectSettings m_after;
        };
    }

    ProjectSession::ProjectSession(Project project, std::span<const EmbeddedFile> engineResources, RecentProjects& recents, const Window& window,
                                   std::function<bool()> isEditing)
        : m_project(std::move(project)),
          m_recents(recents),
          m_isEditing(std::move(isEditing)),
          m_recovery(m_project.DataDir() / "recovery"),
          m_runtime(engineResources, m_project.AssetsDir(), m_project.DataDir() / "cache", RegisterNativeBehaviours),
          m_open(&m_history, m_runtime.Assets(), m_selection),
          m_play(m_runtime.Assets(), m_selection, window),
          m_assetEditor(m_runtime.Assets(), m_history, [this](std::span<const AssetID> removed) { ForgetAssets(removed); },
                        [this](std::span<const AssetID> reimported) { AssetsReimported(reimported); })
    {
        // What is drawn instead of a material that is empty or missing
        m_runtime.Assets().Load(engine_materials::Default(m_runtime.Assets().Database()));
        m_runtime.Assets().Load(engine_materials::Missing(m_runtime.Assets().Database()));

        LoadScene(ChooseScene(m_recents.GetLastScene(m_project.Root())));

        ReadProjectSettings();

        if (!m_projectSettings.Input)
            LOG_ERROR("[Project] Can't read the input actions in {}: {}", Project::kFileName, m_projectSettings.Input.error().Error);
        if (!m_projectSettings.Physics)
            LOG_ERROR("[Project] Can't read gravity and the collision layers in {}: {}", Project::kFileName, m_projectSettings.Physics.error().Error);
    }

    void ProjectSession::SetProjectSettings(const ProjectSettings& settings)
    {
        if (settings == m_projectSettings)
            return;

        ProjectSettings before = m_projectSettings;
        if (!ApplyProjectSettings(settings))
            return;

        m_history.Record(std::make_unique<ProjectSettingsChange>([this](const ProjectSettings& state) { return ApplyProjectSettings(state); },
                                                                 std::move(before), settings), "Change Project Settings");
    }

    bool ProjectSession::ApplyProjectSettings(const ProjectSettings& settings)
    {
        ProjectSettings old = std::exchange(m_projectSettings, settings);
        if (SaveProjectSettings())
            return true;

        m_projectSettings = std::move(old);
        return false;
    }

    void ProjectSession::ReadProjectSettings()
    {
        m_seenAssetsVersion = m_runtime.Assets().Database().Version();

        m_projectSettings = project_settings::Read(m_project.GetSettings(), m_runtime.Assets().Database());

        // A moved asset has a new path, and a stale id or a path-only reference is written as it was found
        SaveProjectSettings();
    }

    bool ProjectSession::SaveProjectSettings()
    {
        nlohmann::ordered_json written = project_settings::Write(m_projectSettings, m_runtime.Assets().Database());
        if (written == m_project.GetSettings())
            return true;

        if (m_project.SetSettings(std::move(written)))
            return true;

        LOG_ERROR("[Project] Can't write the settings to {}", Project::kFileName);
        return false;
    }

    void ProjectSession::SelectAsset(AssetID asset)
    {
        m_selection.Select(asset);

        // To be shown, which is what selecting it is for
        if (asset)
            m_runtime.Assets().Load(asset);
    }

    void ProjectSession::Update(float deltaTime)
    {
        if (m_runtime.Assets().Database().Version() != m_seenAssetsVersion)
        {
            ReadProjectSettings();

            // What came back, like an asset the scene used that was missing
            LoadSceneReferences();
        }

        // Between frames, as loading a scene and restoring a copy change what is drawn
        if (m_sceneToLoad)
            LoadScene(*std::exchange(m_sceneToLoad, std::nullopt));

        if (std::exchange(m_restoreRecovery, false))
            DoRestoreRecovery();

        if (m_wantsPlaying != m_play.IsPlaying() && !m_isEditing())
            m_wantsPlaying ? Play() : Stop();

        if (!m_isEditing())
            m_history.Commit();

        // Not too often, as each copy is serialized on this thread
        m_sinceRecovery += deltaTime;
        if (m_sinceRecovery >= kRecoverySeconds)
        {
            m_sinceRecovery = 0.0f;
            WriteRecovery();
        }
    }

    void ProjectSession::ForgetAssets(std::span<const AssetID> removed)
    {
        const auto isRemoved = [removed](AssetID id) { return std::ranges::find(removed, id) != removed.end(); };

        // Before anything else, as what is selected and what edits are recorded is of the scene that is gone
        const bool sceneRemoved = m_sceneAsset && isRemoved(m_sceneAsset);

        if (sceneRemoved)
        {
            m_open.Content.Open(SceneAsset{}, m_runtime.Assets(), {});
            m_open.Editor.SetDocument({});
        }

        for (const AssetID id : removed)
        {
            m_history.Forget(id);

            if (m_selection.GetAsset() == id)
                m_selection.Clear();
        }

        if (sceneRemoved)
        {
            // Nothing is left of the scene for its copy to restore into
            m_recovery.Remove(RecoveryName(m_sceneAsset));
            LoadScene(ChooseScene({}));
            return;
        }

        // The running one is empty while nothing plays
        EmptySceneInstancesOf(m_open.Content, removed, m_runtime.Assets());
        EmptySceneInstancesOf(m_play.GetScene().Content, removed, m_runtime.Assets());
    }

    SceneID ProjectSession::ChooseScene(AssetID preferred)
    {
        const AssetDatabase& database = m_runtime.Assets().Database();

        // Only a scene that is a file of its own is opened, so not the last scene's id when it has become a model's
        if (m_runtime.Assets().CanSave(preferred))
        {
            if (const std::optional<SceneID> scene = database.TryAs<SceneAsset>(preferred))
                return *scene;
        }

        // Not the engine's template, which is listed too, nor the scene of a model
        const std::vector<const AssetInfo*> scenes = database.List(TypeOf<SceneAsset>());
        const auto first = std::ranges::find_if(scenes, [this](const AssetInfo* scene) { return m_runtime.Assets().CanSave(scene->Id); });

        if (first != scenes.end())
            return m_runtime.Assets().Database().As<SceneAsset>((*first)->Id);

        const std::optional<SceneAsset> created = scene_files::New(m_runtime.Assets());
        return created ? m_runtime.Assets().Create<SceneAsset>("scenes/main.scene", *created) : SceneID{};
    }

    void ProjectSession::OpenScene(SceneID id)
    {
        // What is imported is made again from its file, so a scene of a model can be used but not opened
        const AssetManager& assets = m_runtime.Assets();
        if (id == m_sceneAsset || (assets.Database().GetInfo(id) && !assets.CanSave(id)))
            return;

        RequestClose([this, id] { m_sceneToLoad = id; });
    }

    void ProjectSession::LoadSceneReferences()
    {
        // Walked as it is, as a copy of a large scene on each step would cost more than the loading
        std::vector<AssetID> references;
        const auto add = [&](AssetID id) { references.push_back(id); };
        m_open.Content.ForEachReference(m_runtime.Assets(), add);
        m_play.GetScene().Content.ForEachReference(m_runtime.Assets(), add);

        m_runtime.Assets().Load(references);
    }

    void ProjectSession::ShowScene(const SceneAsset& content, SceneID id, bool matchesFile)
    {
        m_reloadPending = false;

        // What was done to the last scene can't be undone in this one, nor to the open one when what is in it is replaced.
        // What is unsaved still is, but no step brings it back to saved.
        m_history.Clear();

        if (matchesFile)
            m_history.MarkRead(id);
        else
            m_history.MarkUnsaved(id);

        // What its instances use has to be loaded to expand them, and shows as it is now, which can have changed since the
        // scene was last open. A restored copy can refer to what the file doesn't.
        m_runtime.Assets().LoadReferences(ConstAnyPtr(&content));

        m_open.Content.Open(content, m_runtime.Assets(), id);
        m_open.Editor.SetDocument(id);
        m_missingAssets = CountMissing(content, m_runtime.Assets());
    }

    void ProjectSession::ReloadScene()
    {
        const SceneAsset* asset = m_runtime.Assets().Find(m_sceneAsset);
        if (!asset)
            return;

        // The copy of this session is of what was replaced
        ForgetRecovery();
        ShowScene(*asset, m_sceneAsset, true);
    }

    void ProjectSession::Show(EditorScene& scene)
    {
        const ConstEntity selected = GetSelected();
        m_shown = &scene;

        // The same entity of the other scene, or nothing if it isn't there. An asset stays selected.
        if (selected)
            SelectEntity(GetScene().FindEntity(selected.Get<IdComponent>().Id));
    }

    void ProjectSession::Play()
    {
        m_history.BeginBranch();

        // Code of the game can take the editor with it
        WriteRecovery();

        const StartScene open{ std::as_const(m_open.Content).GetRoot(), m_open.Content.GetSettings(), m_sceneAsset };
        m_play.Start({ &open, 1 }, m_projectSettings);
        Show(m_play.GetScene());
    }

    void ProjectSession::Stop()
    {
        m_wantsPlaying = false;

        // While what is selected is still there
        Show(m_open);

        m_history.EndBranch();
        m_play.Stop();
    }

    void ProjectSession::LoadScene(SceneID id)
    {
        if (m_play.IsPlaying())
            Stop();

        m_sceneAsset = {};
        m_reloadPending = false;
        m_recoveryAt.reset();
        m_offeredRecovery.reset();

        if (!id || !m_runtime.Assets().Load(id))
        {
            m_history.Clear();
            m_open.Content.Open(SceneAsset{}, m_runtime.Assets(), {});
            m_open.Editor.SetDocument({});
            return;
        }

        ShowScene(m_runtime.Assets().Get(id), id, true);
        m_sceneAsset = id;

        m_recents.SetLastScene(m_project.Root(), id);

        OfferRecovery(id);
    }

    void ProjectSession::OfferRecovery(SceneID id)
    {
        const std::string name = RecoveryName(id);

        const std::optional<std::filesystem::file_time_type> copied = m_recovery.WrittenAt(name);
        if (!copied)
            return;

        std::error_code error;
        const std::filesystem::file_time_type saved = std::filesystem::last_write_time(m_runtime.Assets().Database().GetFilePath(id), error);

        // A copy older than the file has nothing the file doesn't, as saving removes it. One with the same time is kept, as
        // some file systems only keep whole seconds, which a copy written right after the file shares.
        if (error || *copied < saved)
        {
            m_recovery.Remove(name);
            return;
        }

        m_offeredRecovery = copied;
    }

    void ProjectSession::WriteRecovery()
    {
        // A copy that is offered may be the only trace of lost work, so it isn't written over
        if (!m_sceneAsset || m_offeredRecovery)
            return;

        // Undoing back to the saved state leaves a copy of this session out of date
        if (!IsSceneChanged())
        {
            ForgetRecovery();
            return;
        }

        // On this thread, as it reads the scene and the assets. Only the write to the disk is on another. The history's
        // position tells if it moved since, so an idle scene is not serialized again.
        const uint64_t position = m_history.Position();

        if (m_recoveryAt != position)
        {
            SceneAsset copy;
            m_open.Content.WriteTo(copy, m_runtime.Types());

            m_recovery.Write(RecoveryName(m_sceneAsset), m_runtime.Assets().WriteAsset<SceneAsset>(copy));
            m_recoveryAt = position;
        }
    }

    void ProjectSession::ForgetRecovery()
    {
        // Only a copy of this session. One that was offered and not answered yet may be the only trace of lost work.
        if (!m_recoveryAt)
            return;

        m_recovery.Remove(RecoveryName(m_sceneAsset));
        m_recoveryAt.reset();
    }

    void ProjectSession::RestoreRecovery()
    {
        m_restoreRecovery = true;
    }

    void ProjectSession::DoRestoreRecovery()
    {
        if (!m_offeredRecovery || !m_sceneAsset)
            return;

        const SceneID id = m_sceneAsset;
        const std::string name = RecoveryName(id);
        const AssetInfo* info = m_runtime.Assets().Database().GetInfo(id);

        const std::optional<std::string> text = m_recovery.Read(name);
        std::optional<SceneAsset> restored;
        if (text && info)
            restored = m_runtime.Assets().ParseAsset<SceneAsset>(*text, info->Path);

        if (!restored)
        {
            // It can be of a newer version, for that editor to read
            if (const std::optional<std::filesystem::path> aside = m_recovery.SetAside(name))
                LOG_WARN("[Recovery] The copy of the scene can't be read, and is kept as {}", aside->string());
            else
                LOG_WARN("[Recovery] The copy of the scene can't be read");

            // Still offered if it couldn't be moved
            m_offeredRecovery = m_recovery.WrittenAt(name);
            return;
        }

        // Opened in place of the scene, as an unsaved change of the scene that is saved
        ShowScene(*restored, id, false);
        m_recoveryAt = m_history.Position();
        m_offeredRecovery.reset();
    }

    void ProjectSession::DiscardRecovery()
    {
        if (m_sceneAsset)
            m_recovery.Remove(RecoveryName(m_sceneAsset));

        m_offeredRecovery.reset();
    }

    size_t ProjectSession::TakeMissingAssets()
    {
        return std::exchange(m_missingAssets, 0);
    }

    void ProjectSession::Undo()
    {
        if (m_isEditing())
            return;

        // An edit that wasn't a step yet is the one to undo
        m_history.Commit();

        if (m_history.Undo())
            LoadSceneReferences();
    }

    void ProjectSession::Redo()
    {
        if (m_isEditing())
            return;

        // An edit since the last undo makes a step, which leaves nothing to redo
        m_history.Commit();

        if (m_history.Redo())
            LoadSceneReferences();
    }

    std::vector<AssetID> ProjectSession::UnsavedAssets() const
    {
        std::vector<AssetID> unsaved = m_history.Unsaved();
        std::erase_if(unsaved, [this](AssetID id) { return m_sceneAsset && id == m_sceneAsset; });
        return unsaved;
    }

    bool ProjectSession::Save(AssetID id)
    {
        m_history.Commit();

        AssetManager& assets = m_runtime.Assets();
        const bool isScene = m_sceneAsset && id == m_sceneAsset;

        // The open scene is what its asset is made, which is what the file says
        if (isScene)
        {
            SceneAsset written;
            m_open.Content.WriteTo(written, m_runtime.Types());

            if (!assets.Save(m_sceneAsset, std::move(written)))
                return false;
        }
        else if (!assets.Save(id))
        {
            return false;
        }

        m_history.MarkSaved(id);

        if (isScene)
        {
            // The file is what the scene is, so there is nothing left to choose between
            m_reloadPending = false;
            ForgetRecovery();
        }

        return true;
    }

    bool ProjectSession::SaveAll()
    {
        if (!m_sceneAsset)
            LOG_WARN("[Editor] No scene is open, so no scene was saved");

        // The edit that is being recorded is in what is saved
        m_history.Commit();

        bool saved = true;

        for (const AssetID id : m_history.Unsaved())
            saved = Save(id) && saved;

        return saved;
    }

    void ProjectSession::ReimportChanged()
    {
        // The open scene isn't among the ones to keep, as its changes are asked about
        const ChangedAssets changed = m_runtime.Assets().ReimportChanged(UnsavedAssets());

        for (const AssetID id : changed.Ignored)
            m_history.MarkUnsaved(id);

        AssetsReimported(changed.Imported);
    }

    void ProjectSession::AssetsReimported(std::span<const AssetID> ids)
    {
        const bool sceneReimported = m_sceneAsset && std::ranges::find(ids, m_sceneAsset) != ids.end();

        // The edits of the open scene aren't replaced by its file until they are answered, and another change of the file
        // meanwhile is the same question
        const bool askFirst = sceneReimported && IsSceneChanged();

        for (const AssetID id : ids)
        {
            if (askFirst && id == m_sceneAsset)
                m_history.MarkUnsaved(id);
            else
                m_history.MarkRead(id);
        }

        if (askFirst)
            m_reloadPending = true;
        else if (sceneReimported)
            ReloadScene();
    }

    void ProjectSession::KeepSceneEdits()
    {
        // They are unsaved already, since the file changed
        m_reloadPending = false;
    }

    void ProjectSession::RequestClose(std::function<void()> proceed)
    {
        // Closing normally leaves nothing to recover
        proceed = [this, proceed = std::move(proceed)]
        {
            ForgetRecovery();
            proceed();
        };

        // What was just edited counts
        m_history.Commit();

        if (!m_history.HasUnsaved())
        {
            proceed();
            return;
        }

        m_closeAction = std::move(proceed);
    }

    bool ProjectSession::SaveAllAndClose()
    {
        // A file that can't be written is in the console, and it is better to stay than to lose the edit
        const bool saved = SaveAll();

        if (saved && m_closeAction)
            std::exchange(m_closeAction, {})();

        return saved;
    }

    void ProjectSession::DiscardAllAndClose()
    {
        const bool sceneChanged = IsSceneChanged();

        // The scene's asset is as its file says, as only saving changes it, so it is the live scene that is replaced
        std::vector<AssetID> reverted = UnsavedAssets();

        // One whose file can't be read keeps its edits, so it is still unsaved
        std::erase_if(reverted, [this](AssetID id) { return !m_runtime.Assets().Revert(id); });
        AssetsReimported(reverted);

        if (sceneChanged)
            ReloadScene();

        if (m_closeAction)
            std::exchange(m_closeAction, {})();
    }

    void ProjectSession::CancelClose()
    {
        m_closeAction = {};
    }
}
