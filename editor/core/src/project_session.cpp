#include "crimson/editor/project_session.hpp"

#include <algorithm>
#include <string>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <vector>

#include <crimson/core/log.hpp>
#include <crimson/scene/scene_file.hpp>
#include <crimson/scene/scene_instances.hpp>

namespace crimson::editor
{
    // The only part of the recovery files that knows they are scenes
    static std::string RecoveryName(SceneID id)
    {
        return id.ToString() + ".scene";
    }

    // The references in a scene's entities to assets that aren't there, not counting what's inside its instances
    static size_t CountMissing(const SceneEntities& entities, const AssetManager& assets)
    {
        size_t missing = 0;

        FieldTraits<SceneEntities>::ForEachReference(entities, assets.Context(), [&](AssetID id) { missing += assets.Database().IsMissing(id); });
        return missing;
    }

    ProjectSession::ProjectSession(Project project, std::span<const EmbeddedFile> engineResources, RecentProjects& recents, std::function<bool()> isEditing)
        : m_project(std::move(project)),
          m_recents(recents),
          m_isEditing(std::move(isEditing)),
          m_recovery(m_project.DataDir() / "recovery"),
          m_runtime(engineResources, m_project.AssetsDir(), m_project.DataDir() / "cache"),
          m_assetEdits(m_runtime.Assets()),
          m_sceneEdits(m_runtime.Assets())
    {
        // In the order the sources are collected from, which is the order a step's changes are redone in
        m_history.AddSource(m_sceneEdits);
        m_history.AddSource(m_assetEdits);

        // What is drawn instead of a material that is empty or missing
        m_runtime.Assets().Load(engine_materials::Default(m_runtime.Assets().Database()));
        m_runtime.Assets().Load(engine_materials::Missing(m_runtime.Assets().Database()));

        LoadScene(ChooseScene(m_recents.GetLastScene(m_project.Root())));

        ReadProjectSettings();
    }

    void ProjectSession::SetProjectSettings(const ProjectSettings& settings)
    {
        if (settings == m_projectSettings)
            return;

        ProjectSettings old = std::exchange(m_projectSettings, settings);

        if (!SaveProjectSettings())
            m_projectSettings = old;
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

    void ProjectSession::SelectEntity(Entity entity)
    {
        m_selected = entity;
        m_selectedAsset = {};
        m_sceneEdits.RecordSelection(entity ? entity.Get<IdComponent>().Id : EntityID{});
    }

    void ProjectSession::SyncUnsaved()
    {
        // The manager also marks what changed outside of any step, like the settings an extracted asset gets
        for (const AssetID id : m_runtime.Assets().Unsaved())
        {
            if (!m_history.Knows(id))
                m_history.MarkUnsaved(id);
        }
    }

    void ProjectSession::SelectAsset(AssetID asset)
    {
        m_selected = {};
        m_selectedAsset = asset;
        m_sceneEdits.RecordSelection({});

        // To be shown, which is what selecting it is for
        if (asset)
            m_runtime.Assets().Load(asset);
    }

    bool ProjectSession::Commit()
    {
        const bool committed = m_history.Commit();

        SyncUnsaved();

        // What the step made the scene refer to
        if (committed)
            LoadReferences(m_scene.Entities());

        return committed;
    }

    void ProjectSession::Update(float deltaTime)
    {
        if (m_runtime.Assets().Database().Version() != m_seenAssetsVersion)
        {
            ReadProjectSettings();

            // What came back, like an asset the scene used that was missing
            LoadReferences(m_scene.Entities());
        }

        // Between frames, as loading a scene and restoring a copy change what is drawn
        if (m_sceneToLoad)
        {
            LoadScene(*std::exchange(m_sceneToLoad, std::nullopt));
            m_edited = true;
        }

        if (std::exchange(m_restoreRecovery, false))
        {
            DoRestoreRecovery();
            m_edited = true;
        }

        // An edit is a step on the frame after it is done, as fields take what the asset picker chose, and the material
        // Inspector prunes to a new shader, once the picker is closed. Those that aren't noticed here are by the timer below.
        const bool editing = m_isEditing();
        const bool ended = m_wasEditing && !editing;
        const bool settled = !editing && !ended;
        if (settled && (m_editEnded || m_edited))
            Commit();

        m_wasEditing = editing;
        m_editEnded = ended;
        m_edited = false;

        m_sinceCommit += deltaTime;
        if (m_sinceCommit >= kCommitSeconds)
        {
            m_sinceCommit = 0.0f;

            if (settled)
                Commit();
        }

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
            m_scene.Open(SceneAsset{}, m_runtime.Assets(), {});
            m_sceneEdits.SetScene(m_scene, {});
            m_selected = {};
        }

        for (const AssetID id : removed)
        {
            m_assetEdits.Forget(id);
            m_history.Forget(id);

            if (m_selectedAsset == id)
                SelectAsset({});
        }

        if (sceneRemoved)
        {
            // Nothing is left of the scene for its copy to restore into
            m_recovery.Remove(RecoveryName(m_sceneAsset));
            LoadScene(ChooseScene({}));
            return;
        }

        std::vector<Entity> emptied;

        for (auto [handle, instance] : m_scene.View<SceneInstanceComponent>().each())
        {
            if (isRemoved(instance.Scene))
                emptied.push_back(m_scene.GetEntity(handle));
        }

        for (const Entity instance : emptied)
        {
            // It can be inside of another one that just went
            if (instance)
                EmptySceneInstance(instance, m_scene);
        }
    }

    SceneID ProjectSession::ChooseScene(AssetID preferred)
    {
        const AssetDatabase& database = m_runtime.Assets().Database();

        // Only a scene that is a file of its own is opened, so not the last scene's id when it has become a model's
        if (const AssetInfo* info = database.GetInfo(preferred); info && IsOwnAsset(*info))
        {
            if (const std::optional<SceneID> scene = database.TryAs<SceneAsset>(preferred))
                return *scene;
        }

        // Not the engine's template, which is listed too, nor the scene of a model
        const std::vector<const AssetInfo*> scenes = database.List(TypeOf<SceneAsset>());
        const auto first = std::ranges::find_if(scenes, [](const AssetInfo* scene) { return IsOwnAsset(*scene); });

        if (first != scenes.end())
            return m_runtime.Assets().Database().As<SceneAsset>((*first)->Id);

        const std::optional<SceneAsset> created = scene_files::New(m_runtime.Assets());
        return created ? m_runtime.Assets().Create<SceneAsset>("scenes/main.scene", *created) : SceneID{};
    }

    void ProjectSession::OpenScene(SceneID id)
    {
        // What is imported is made again from its file, so a scene of a model can be used but not opened
        const AssetInfo* info = m_runtime.Assets().Database().GetInfo(id);
        if (id == m_sceneAsset || (info && !IsOwnAsset(*info)))
            return;

        RequestClose([this, id] { m_sceneToLoad = id; });
    }

    void ProjectSession::LoadReferences(const SceneEntities& entities)
    {
        AssetManager& assets = m_runtime.Assets();

        // Once each, as many entities use the same asset
        std::unordered_set<AssetID> referred;
        FieldTraits<SceneEntities>::ForEachReference(entities, assets.Context(), [&](AssetID id) { referred.insert(id); });

        for (const AssetID id : referred)
            assets.Load(id);
    }

    void ProjectSession::ShowScene(const SceneAsset& content, SceneID id, bool matchesFile)
    {
        m_selected = {};
        m_reloadPending = false;

        // What was done to the last scene can't be undone in this one, nor to the open one when what is in it is replaced.
        // What is unsaved still is, but no step brings it back to saved.
        m_history.Clear();

        if (matchesFile)
            m_history.MarkSaved(id);
        else
            m_history.MarkUnsaved(id);

        SyncUnsaved();

        // What its instances use has to be loaded to expand them, and shows as it is now, which can have changed since the
        // scene was last open. A restored copy can refer to what the file doesn't.
        LoadReferences(content.Entities);

        m_scene.Open(content, m_runtime.Assets(), id);
        m_sceneEdits.SetScene(m_scene, id);
        m_missingAssets = CountMissing(content.Entities, m_runtime.Assets());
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

    void ProjectSession::LoadScene(SceneID id)
    {
        m_sceneAsset = {};
        m_reloadPending = false;
        m_recoveryAt.reset();
        m_offeredRecovery.reset();

        if (!id || !m_runtime.Assets().Load(id))
        {
            m_selected = {};
            m_scene.Open(SceneAsset{}, m_runtime.Assets(), {});
            m_sceneEdits.SetScene(m_scene, {});
            m_history.Clear();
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
        if (!m_sceneAsset)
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
            m_scene.WriteTo(copy, m_runtime.Types());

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
            LOG_WARN("[Recovery] The copy of the scene can't be read, so it is deleted");
            m_recovery.Remove(name);
            m_offeredRecovery.reset();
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
        Commit();
        FinishUndoRedo(m_history.Undo());
    }

    void ProjectSession::Redo()
    {
        if (m_isEditing())
            return;

        // An edit since the last undo makes a step, which leaves nothing to redo
        Commit();
        FinishUndoRedo(m_history.Redo());
    }

    void ProjectSession::FinishUndoRedo(bool applied)
    {
        // Taken even when it isn't used, so a step without a scene part can't find an old one
        const EntityID restored = m_sceneEdits.TakeRestoredSelection();

        // An entity that comes back is a new one, so what was selected is found again by its id
        if (applied && !m_selected)
        {
            if (const Entity entity = m_scene.FindEntity(restored))
                SelectEntity(entity);
        }

        // Back at the step something was saved at, it is as its file says again
        for (const AssetID id : m_runtime.Assets().Unsaved())
        {
            if (!m_history.IsUnsaved(id))
                m_runtime.Assets().MarkSaved(id);
        }

        // What an undone or redone step refers to
        LoadReferences(m_scene.Entities());

        // An entity that was destroyed has no id to give, and is not selected any more
        m_sceneEdits.RecordSelection(m_selected ? m_selected.Get<IdComponent>().Id : EntityID{});
    }

    bool ProjectSession::Save(AssetID id)
    {
        Commit();

        AssetManager& assets = m_runtime.Assets();
        const bool isScene = m_sceneAsset && id == m_sceneAsset;

        // The open scene is what its asset is made, which is what the file says
        const bool saved = isScene
            ? assets.Save(m_sceneAsset, [this](SceneAsset& asset) { m_scene.WriteTo(asset, m_runtime.Types()); })
            : assets.Save(id);

        if (!saved)
            return false;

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
        Commit();

        bool saved = true;

        for (const AssetID id : m_history.Unsaved())
            saved = Save(id) && saved;

        return saved;
    }

    void ProjectSession::AssetsReimported(std::span<const AssetID> ids)
    {
        const bool sceneReimported = m_sceneAsset && std::ranges::find(ids, m_sceneAsset) != ids.end();

        // The edits of the open scene aren't replaced by its file until they are answered, and another change of the file
        // meanwhile is the same question
        const bool askFirst = sceneReimported && IsSceneChanged();

        // What they are now is what their files say, which no step of the history knows
        for (const AssetID id : ids)
        {
            if (!askFirst || id != m_sceneAsset)
                m_history.MarkSaved(id);
        }

        if (askFirst)
            m_reloadPending = true;
        else if (sceneReimported)
            ReloadScene();
    }

    void ProjectSession::KeepSceneEdits()
    {
        if (!m_reloadPending)
            return;

        // Undoing back to where it was saved isn't the file any more
        m_history.MarkUnsaved(m_sceneAsset);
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
        Commit();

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
        std::vector<AssetID> unsaved = m_history.Unsaved();
        std::erase_if(unsaved, [this](AssetID id) { return m_sceneAsset && id == m_sceneAsset; });

        for (const AssetID id : unsaved)
            m_runtime.Assets().Revert(id);

        AssetsReimported(unsaved);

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
