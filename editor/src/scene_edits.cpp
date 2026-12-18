#include "crimson_editor/scene_edits.hpp"

#include <algorithm>
#include <memory>
#include <ranges>
#include <utility>

#include <crimson/asset_manager/asset_manager.hpp>
#include <crimson/types/type_registry.hpp>
#include <crimson/scene/entity_copy.hpp>
#include <crimson/scene/scene_file.hpp>
#include <crimson/scene/scene_instances.hpp>

namespace crimson::editor
{
    // Every entity of a snapshot, which is the one it is of and what is under it
    static std::vector<EntityID> IdsOf(EntityState& state)
    {
        std::vector<EntityID> ids;

        for (const auto [handle, name] : state.Snapshot.GetRegistry().view<NameComponent>().each())
            ids.push_back(name.Id);

        return ids;
    }

    // The references the entity's copy holds, which are as the scene's were when it was taken
    static void RetargetState(std::optional<EntityState>& state, const DocumentContext& context, const RefRetarget& retarget)
    {
        if (state)
            FieldTraits<SceneEntities>::RetargetReferences(state->Snapshot, context, retarget);
    }

    SceneEdits::SceneEdits(AssetManager& assets) : m_assets(assets)
    {
    }

    void SceneEdits::SetScene(Scene& scene, SceneID id)
    {
        m_scene = &scene;
        m_sceneId = id;
        Discard();
    }

    void SceneEdits::MarkScene()
    {
        if (m_sceneId)
            m_assets.Edit(m_sceneId);
    }

    EntityState SceneEdits::Capture(Entity entity, bool withChildren)
    {
        const entt::entity parent = entity.GetComponent<RelationshipComponent>().Parent;

        EntityState state;
        CopyEntity(entity, state.Snapshot, {}, m_assets.Types(), withChildren);

        state.Parent = parent != entt::null ? m_scene->GetEntity(parent).GetComponent<NameComponent>().Id : EntityID{};
        state.Index = m_scene->GetSiblingIndex(entity);
        return state;
    }

    SceneEdits::Pending* SceneEdits::FindPending(EntityID id)
    {
        const auto found = std::ranges::find(m_pending, id, &Pending::Id);
        return found != m_pending.end() ? &*found : nullptr;
    }

    void SceneEdits::Record(Entity entity)
    {
        if (!entity || entity.HasComponent<InstancedComponent>())
            return;

        const EntityID id = entity.GetComponent<NameComponent>().Id;
        if (!FindPending(id))
            m_pending.push_back({ id, Capture(entity, false) });
    }

    void SceneEdits::RecordCreated(Entity entity)
    {
        if (!entity || entity.HasComponent<InstancedComponent>())
            return;

        const EntityID id = entity.GetComponent<NameComponent>().Id;
        if (!FindPending(id))
            m_pending.push_back({ id, std::nullopt });
    }

    void SceneEdits::RecordDestroy(Entity entity)
    {
        if (!entity || entity.HasComponent<InstancedComponent>())
            return;

        // What is under it comes back with it, so it isn't recorded on its own as well
        EntityState state = Capture(entity, true);
        const EntityID id = state.Root().GetComponent<NameComponent>().Id;

        const std::vector<EntityID> ids = IdsOf(state);
        std::erase_if(m_pending, [&](const Pending& pending) { return pending.Id != id && std::ranges::find(ids, pending.Id) != ids.end(); });

        if (Pending* pending = FindPending(id))
        {
            // Recorded before in this step: as it was then, with what is under it now
            pending->Destroyed = true;

            if (pending->Before)
            {
                OverwriteEntity(pending->Before->Root(), state.Root(), m_assets.Types());
                pending->Before->Snapshot = std::move(state.Snapshot);
            }

            return;
        }

        m_pending.push_back({ id, std::move(state), true });
    }

    void SceneEdits::RecordSettings()
    {
        if (!m_settingsBefore)
            m_settingsBefore = m_scene->Settings;
    }

    // What one commit took from the scene, which puts the entities and the settings back or forward again
    class SceneEdits::Change final : public EditChange
    {
    public:
        Change(SceneEdits& edits, std::vector<EntityChange> entities, std::optional<std::pair<SceneSettings, SceneSettings>> settings, EntityID selected)
            : m_edits(edits), m_entities(std::move(entities)), m_settings(std::move(settings)), m_selected(selected)
        {
        }

        void Undo() override
        {
            m_edits.m_restoredSelection = m_selected;

            for (EntityChange& change : std::views::reverse(m_entities))
                m_edits.Apply(change.Id, change.Before);

            if (m_settings)
                m_edits.m_scene->Settings = m_settings->first;

            m_edits.MarkScene();
        }

        void Redo() override
        {
            m_edits.m_restoredSelection = m_selected;

            for (EntityChange& change : m_entities)
                m_edits.Apply(change.Id, change.After);

            if (m_settings)
                m_edits.m_scene->Settings = m_settings->second;

            m_edits.MarkScene();
        }

        void RetargetReferences(const RefRetarget& retarget) override
        {
            for (EntityChange& change : m_entities)
            {
                RetargetState(change.Before, m_edits.m_assets.Context(), retarget);
                RetargetState(change.After, m_edits.m_assets.Context(), retarget);
            }
        }
    private:
        SceneEdits& m_edits;
        std::vector<EntityChange> m_entities; // in the order they were recorded
        std::optional<std::pair<SceneSettings, SceneSettings>> m_settings;
        EntityID m_selected; // the entity that was selected before the edit, for undo to select again
    };

    void SceneEdits::Collect(std::vector<std::unique_ptr<EditChange>>& changes)
    {
        std::vector<EntityChange> entities;

        for (Pending& pending : m_pending)
        {
            const Entity entity = pending.Destroyed ? Entity{} : m_scene->FindEntity(pending.Id);
            std::optional<EntityState> after = entity ? std::optional(Capture(entity, false)) : std::nullopt;

            // Whether it is the same as it was is the entity's fields, its place among the others, and its parent
            const bool same = after && pending.Before
                ? after->Parent == pending.Before->Parent && after->Index == pending.Before->Index && SameEntity(after->Root(), pending.Before->Root(), m_assets.Types())
                : !after && !pending.Before;

            if (!same)
                entities.push_back({ pending.Id, std::move(pending.Before), std::move(after) });
        }

        std::optional<std::pair<SceneSettings, SceneSettings>> settings;
        if (m_settingsBefore && *m_settingsBefore != m_scene->Settings)
            settings = std::pair(*m_settingsBefore, m_scene->Settings);

        m_pending.clear();
        m_settingsBefore.reset();

        if (!entities.empty() || settings)
        {
            changes.push_back(std::make_unique<Change>(*this, std::move(entities), std::move(settings), m_selected));
            MarkScene();
        }
    }

    void SceneEdits::RetargetReferences(const RefRetarget& retarget)
    {
        for (Pending& pending : m_pending)
            RetargetState(pending.Before, m_assets.Context(), retarget);
    }

    void SceneEdits::Apply(EntityID id, std::optional<EntityState>& state)
    {
        Entity entity = m_scene->FindEntity(id);

        if (!state)
        {
            m_scene->DestroyEntity(entity);
            return;
        }

        const Entity parent = state->Parent ? m_scene->FindEntity(state->Parent) : Entity{};

        if (!entity)
        {
            // With the ids it had, and what was under it, and an instance among it gets what is under it again
            entity = CopyEntity(state->Root(), m_scene->Entities(), parent, m_assets.Types(), true);
            ExpandSceneInstances(*m_scene, m_assets, m_sceneId);
        }
        else
        {
            // The entity's transform is relative to the parent it had then
            m_scene->SetParent(entity, parent);
            OverwriteEntity(state->Root(), entity, m_assets.Types());
        }

        if (entity)
            m_scene->SetSiblingIndex(entity, state->Index);
    }

    void SceneEdits::Discard()
    {
        m_pending.clear();
        m_settingsBefore.reset();
        m_selected = {};
        m_restoredSelection = {};
    }
}
