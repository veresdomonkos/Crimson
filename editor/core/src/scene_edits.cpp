#include "crimson/editor/scene_edits.hpp"

#include <algorithm>
#include <cassert>
#include <memory>
#include <ranges>
#include <utility>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/types/type_registry.hpp>
#include <crimson/scene/entity_copy.hpp>
#include <crimson/scene/scene_instances.hpp>

namespace crimson::editor
{
    // Gives the entity the value, which is no component for an empty one
    static void PutComponent(Entity entity, const ComponentValue& value)
    {
        const TypeInfo& type = *value.Type;

        if (!value.Value)
        {
            if (entity.Has(type))
                entity.Remove(type);

            return;
        }

        if (!entity.Has(type))
            entity.Emplace(type);

        entity.Patch(type, [&](MutAnyPtr target) { type.Value->Assign(target, value.Value.View()); });
    }

    // The transform is last, so that putting an entity back in its place before it can't move it from the transform it had
    static void PutComponents(Entity entity, const std::vector<ComponentValue>& values)
    {
        const TypeInfo& transform = TypeOf<TransformComponent>();

        for (const ComponentValue& value : values)
        {
            if (value.Type != &transform)
                PutComponent(entity, value);
        }

        for (const ComponentValue& value : values)
        {
            if (value.Type == &transform)
                PutComponent(entity, value);
        }
    }

    SceneEdits::SceneEdits(AssetManager& assets) : m_assets(assets)
    {
    }

    SceneEdits::~SceneEdits()
    {
        Detach();
    }

    void SceneEdits::SetScene(Scene& scene, SceneID id)
    {
        m_scene = &scene;
        m_sceneId = id;
        m_selected = {};
        scene.SetObserver(this);
        Discard();
    }

    void SceneEdits::Detach()
    {
        if (!m_scene)
            return;

        m_scene->SetObserver(nullptr);
        m_scene = nullptr;
        Discard();
    }

    void SceneEdits::MarkScene()
    {
        if (m_sceneId)
            m_assets.Edit(m_sceneId);
    }

    // Writes made by undo and redo, which are not edits
    class SceneEdits::Applying
    {
    public:
        explicit Applying(SceneEdits& edits) : m_edits(edits), m_was(std::exchange(edits.m_applying, true)) {}
        ~Applying() { m_edits.m_applying = m_was; }

        Applying(const Applying&) = delete;
        Applying& operator=(const Applying&) = delete;
    private:
        SceneEdits& m_edits;
        bool m_was;
    };

    EntityPlace SceneEdits::PlaceOf(Entity entity)
    {
        const entt::entity parent = entity.Get<RelationshipComponent>().Parent;
        return { parent != entt::null ? m_scene->GetEntity(parent).Get<IdComponent>().Id : EntityID{}, m_scene->GetSiblingIndex(entity) };
    }

    EntityState SceneEdits::Capture(Entity entity, bool withChildren)
    {
        const EntityPlace place = PlaceOf(entity);

        EntityState state;
        CopyEntity(entity, state.Snapshot, {}, m_assets.Types(), withChildren);

        state.Parent = place.Parent;
        state.Index = place.Index;
        return state;
    }

    SceneEdits::Pending* SceneEdits::FindPending(EntityID id)
    {
        const auto found = std::ranges::find(m_pending, id, &Pending::Id);
        return found != m_pending.end() ? &*found : nullptr;
    }

    void SceneEdits::Begin()
    {
        if (!m_begun)
        {
            m_begun = true;
            m_selectedBefore = m_selected;
        }
    }

    SceneEdits::Pending* SceneEdits::Touch(Entity entity)
    {
        // What is inside an instance is its scene's, written only by the engine, which the scene doesn't tell of
        assert(!entity.Has<InstancedComponent>());

        Begin();

        const EntityID id = entity.Get<IdComponent>().Id;
        if (Pending* found = FindPending(id))
            return found;

        m_pending.push_back({ .Id = id });
        return &m_pending.back();
    }

    void SceneEdits::BeforeComponentWrite(Entity entity, const TypeInfo& component)
    {
        if (m_applying)
            return;

        Pending* pending = Touch(entity);

        // One made in this step is taken whole at the end, and only the first write to a component counts
        if (pending->What != Kind::Changed || std::ranges::find(pending->Components, &component, &ComponentValue::Type) != pending->Components.end())
            return;

        const ConstAnyPtr current = entity.Find(component);
        pending->Components.push_back({ &component, current ? component.Value->Copy(current) : AnyValue{} });
    }

    void SceneEdits::BeforePlaceWrite(Entity entity)
    {
        if (m_applying)
            return;

        Pending* pending = Touch(entity);

        if (pending->What == Kind::Changed && !pending->Place)
            pending->Place = PlaceOf(entity);
    }

    void SceneEdits::AfterCreate(Entity entity)
    {
        if (m_applying)
            return;

        Begin();

        const EntityID id = entity.Get<IdComponent>().Id;
        if (!FindPending(id))
            m_pending.push_back({ .Id = id, .What = Kind::Created });
    }

    void SceneEdits::BeforeDestroy(Entity entity)
    {
        if (m_applying)
            return;

        assert(!entity.Has<InstancedComponent>());
        Begin();
        RecordDestroy(entity);
    }

    bool SceneEdits::IsCreated(EntityID id)
    {
        const Pending* pending = FindPending(id);
        return pending && pending->What == Kind::Created;
    }

    void SceneEdits::RecordDestroy(Entity entity)
    {
        const EntityID id = entity.Get<IdComponent>().Id;

        // What goes with it. One from before the step under one made in it doesn't come back with that, so its deletion
        // is recorded on its own, first.
        std::vector<EntityID> under{ id };
        std::vector<Entity> open{ entity };

        while (!open.empty())
        {
            const Entity parent = open.back();
            open.pop_back();

            const bool parentCreated = IsCreated(parent.Get<IdComponent>().Id);

            for (const entt::entity handle : parent.Get<RelationshipComponent>().Children)
            {
                const Entity child = m_scene->GetEntity(handle);
                if (child.Has<InstancedComponent>())
                    continue;

                const EntityID childId = child.Get<IdComponent>().Id;

                if (parentCreated && !IsCreated(childId))
                {
                    RecordDestroy(child);
                    continue;
                }

                under.push_back(childId);
                open.push_back(child);
            }
        }

        const auto isUnder = [&](const Pending& pending) { return pending.What != Kind::Recorded && std::ranges::find(under, pending.Id) != under.end(); };

        // Made in this step and gone in it, as is all that is left under it, so there is nothing to undo
        if (IsCreated(id))
        {
            std::erase_if(m_pending, isUnder);
            return;
        }

        // What comes back is what is there now, and what the ones in it did before is undone after, in the order it was done
        EntityState state = Capture(entity, true);

        for (Pending& pending : m_pending)
        {
            if (!isUnder(pending))
                continue;

            if (pending.What == Kind::Created)
            {
                // It wasn't there, and what is under it went along with it
                if (const Entity made = state.Snapshot.FindEntity(pending.Id))
                    state.Snapshot.Destroy(made);

                continue;
            }

            if (std::optional<EntityChange> change = Finish(pending, m_scene->FindEntity(pending.Id)))
            {
                pending.What = Kind::Recorded;
                pending.Recorded = std::move(*change);
            }
        }

        std::erase_if(m_pending, isUnder);
        m_pending.push_back({ .Id = id, .What = Kind::Recorded, .Recorded = { .Id = id, .Before = std::move(state) } });
    }

    void SceneEdits::BeforeSettingsWrite()
    {
        if (m_applying)
            return;

        Begin();

        if (!m_settingsBefore)
            m_settingsBefore = m_scene->GetSettings();
    }

    // What one commit took from the scene, which puts the entities and the settings back or forward again
    class SceneEdits::Change final : public EditChange
    {
    public:
        Change(SceneEdits& edits, SceneID scene, std::vector<EntityChange> entities, std::optional<std::pair<SceneSettings, SceneSettings>> settings, EntityID selected)
            : m_edits(edits), m_scene(scene), m_entities(std::move(entities)), m_settings(std::move(settings)), m_selected(selected)
        {
        }

        AssetID Document() const override { return m_scene; }

        void Undo() override
        {
            m_edits.m_restoredSelection = m_selected;

            {
                const Applying applying(m_edits);

                for (EntityChange& change : std::views::reverse(m_entities))
                    m_edits.ApplyChange(change, false);

                if (m_settings)
                    m_edits.m_scene->PatchSettings([&](SceneSettings& settings) { settings = m_settings->first; });
            }

            m_edits.MarkScene();
        }

        void Redo() override
        {
            m_edits.m_restoredSelection = m_selected;

            {
                const Applying applying(m_edits);

                for (EntityChange& change : m_entities)
                    m_edits.ApplyChange(change, true);

                if (m_settings)
                    m_edits.m_scene->PatchSettings([&](SceneSettings& settings) { settings = m_settings->second; });
            }

            m_edits.MarkScene();
        }

    private:
        SceneEdits& m_edits;
        SceneID m_scene; // the document it changes, which is none for a scene with no asset
        std::vector<EntityChange> m_entities; // in the order they were recorded
        std::optional<std::pair<SceneSettings, SceneSettings>> m_settings;
        EntityID m_selected; // the entity that was selected before the edit, for undo to select again
    };

    std::optional<EntityChange> SceneEdits::Finish(Pending& pending, Entity entity)
    {
        // Only what is different from before counts, so what was changed back is no edit
        EntityChange change{ .Id = pending.Id };

        for (ComponentValue& before : pending.Components)
        {
            const ConstAnyPtr current = entity.Find(*before.Type);
            AnyValue after = current ? before.Type->Value->Copy(current) : AnyValue{};

            const bool same = before.Value && after ? before.Type->Value->Equal(before.Value.View(), after.View()) : !before.Value && !after;
            if (same)
                continue;

            change.AfterComponents.push_back({ before.Type, std::move(after) });
            change.BeforeComponents.push_back(std::move(before));
        }

        if (pending.Place)
        {
            const EntityPlace now = PlaceOf(entity);

            if (*pending.Place != now)
                change.Place = std::pair(*pending.Place, now);
        }

        if (change.BeforeComponents.empty() && !change.Place)
            return std::nullopt;

        return change;
    }

    void SceneEdits::Collect(std::vector<std::unique_ptr<EditChange>>& changes)
    {
        std::vector<EntityChange> entities;

        for (Pending& pending : m_pending)
        {
            if (pending.What == Kind::Recorded)
            {
                entities.push_back(std::move(pending.Recorded));
                continue;
            }

            const Entity entity = m_scene->FindEntity(pending.Id);
            if (!entity)
                continue;

            if (pending.What == Kind::Created)
            {
                entities.push_back({ .Id = pending.Id, .After = Capture(entity, false) });
                continue;
            }

            if (std::optional<EntityChange> change = Finish(pending, entity))
                entities.push_back(std::move(*change));
        }

        std::optional<std::pair<SceneSettings, SceneSettings>> settings;
        if (m_settingsBefore && *m_settingsBefore != m_scene->GetSettings())
            settings = std::pair(*m_settingsBefore, m_scene->GetSettings());

        const EntityID selected = m_selectedBefore;

        m_pending.clear();
        m_settingsBefore.reset();
        m_begun = false;

        if (!entities.empty() || settings)
        {
            changes.push_back(std::make_unique<Change>(*this, m_sceneId, std::move(entities), std::move(settings), selected));
            MarkScene();
        }
    }

    void SceneEdits::ApplyChange(EntityChange& change, bool forward)
    {
        // Made or deleted: put there or taken away
        if (change.Before || change.After)
        {
            Apply(change.Id, forward ? change.After : change.Before);
            return;
        }

        const Entity entity = m_scene->FindEntity(change.Id);
        if (!entity)
            return;

        // The place first, as a transform is relative to the parent it had then
        if (change.Place)
        {
            const EntityPlace& place = forward ? change.Place->second : change.Place->first;

            m_scene->SetParent(entity, place.Parent ? m_scene->FindEntity(place.Parent) : Entity{});
            m_scene->SetSiblingIndex(entity, place.Index);
        }

        PutComponents(entity, forward ? change.AfterComponents : change.BeforeComponents);
    }

    void SceneEdits::Apply(EntityID id, std::optional<EntityState>& state)
    {
        Entity entity = m_scene->FindEntity(id);

        if (!state)
        {
            m_scene->DestroyEntity(entity);
            return;
        }

        if (entity)
            return;

        const Entity parent = state->Parent ? m_scene->FindEntity(state->Parent) : Entity{};

        // With the ids it had, and what was under it, and an instance among it gets what is under it again
        entity = CopyEntity(state->Root(), m_scene->Entities(), parent, m_assets.Types(), true);
        ExpandSceneInstances(*m_scene, m_assets, m_sceneId);

        if (entity)
            m_scene->SetSiblingIndex(entity, state->Index);
    }

    void SceneEdits::Discard()
    {
        m_pending.clear();
        m_settingsBefore.reset();
        m_begun = false;
        m_restoredSelection = {};
    }
}
