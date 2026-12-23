#include "crimson/editor/scene_editor.hpp"

#include <algorithm>
#include <cassert>
#include <memory>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/entity_copy.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/scene/scene_fragment.hpp>
#include <crimson/scene/scene_instances.hpp>

#include "crimson/editor/edit_history.hpp"
#include "crimson/editor/selection.hpp"

namespace crimson::editor
{
    namespace
    {
        // Gives the entity the value, which is no component for an empty one
        void PutComponent(Entity entity, const TypeInfo& type, const AnyValue& value)
        {
            if (!value)
            {
                entity.Remove(type);
                return;
            }

            if (!entity.Has(type))
                entity.Emplace(type);

            entity.Patch(type, [&](MutAnyPtr target) { type.Object.Assign(target, value.View()); });
        }

        // The entity's parent and its place among its siblings
        struct EntityPlace
        {
            EntityID Parent;
            size_t Index = 0;

            bool operator==(const EntityPlace&) const = default;
        };

        EntityPlace PlaceOf(const Scene& scene, ConstEntity entity)
        {
            const ConstEntity parent = scene.GetEntity(entity.Get<RelationshipComponent>().Parent);
            return { parent.Get<IdComponent>().Id, scene.GetSiblingIndex(entity) };
        }

        // What every change of the scene has. An entity is kept by its id, as one that comes back is a new one.
        class SceneChange : public EditChange
        {
        public:
            SceneChange(Scene& scene, SceneID document) : m_scene(scene), m_document(document) {}

            AssetID Document() const override { return m_document; }
        protected:
            Scene& m_scene;
            SceneID m_document;
        };

        // The value of an entity's component before and after, each empty for none
        class ComponentChange final : public SceneChange
        {
        public:
            ComponentChange(Scene& scene, SceneID document, EntityID entity, const TypeInfo& type, AnyValue before, AnyValue after)
                : SceneChange(scene, document), m_entity(entity), m_type(type), m_before(std::move(before)), m_after(std::move(after)) {}

            bool Undo() override { return Apply(m_before); }
            bool Redo() override { return Apply(m_after); }

            bool Merge(EditChange& later) override
            {
                auto* same = dynamic_cast<ComponentChange*>(&later);
                if (!same || same->m_entity != m_entity || &same->m_type != &m_type)
                    return false;

                m_after = std::move(same->m_after);
                return true;
            }

            bool SetsValue() const override { return true; }
            bool IsNoOp() const override { return m_before && m_after ? Equal(m_before.View(), m_after.View()) : !m_before && !m_after; }
        private:
            bool Apply(const AnyValue& value)
            {
                const Entity entity = m_scene.FindEntity(m_entity);
                if (!entity)
                    return false;

                PutComponent(entity, m_type, value);
                return true;
            }

            EntityID m_entity;
            const TypeInfo& m_type;
            AnyValue m_before;
            AnyValue m_after;
        };

        // Where an entity is, with its transform, which moving it between parents rounds
        struct Placement
        {
            EntityPlace Place;
            TransformComponent Transform;

            bool operator==(const Placement&) const = default;
        };

        class PlaceChange final : public SceneChange
        {
        public:
            PlaceChange(Scene& scene, SceneID document, EntityID entity, Placement before, Placement after)
                : SceneChange(scene, document), m_entity(entity), m_before(std::move(before)), m_after(std::move(after)) {}

            bool Undo() override { return Apply(m_before); }
            bool Redo() override { return Apply(m_after); }

            bool Merge(EditChange& later) override
            {
                auto* same = dynamic_cast<PlaceChange*>(&later);
                if (!same || same->m_entity != m_entity)
                    return false;

                m_after = std::move(same->m_after);
                return true;
            }

            bool SetsValue() const override { return false; }
            bool IsNoOp() const override { return m_before == m_after; }
        private:
            bool Apply(const Placement& placement)
            {
                const Entity entity = m_scene.FindEntity(m_entity);
                if (!entity)
                    return false;

                m_scene.Move(entity, m_scene.FindEntity(placement.Place.Parent), placement.Place.Index);
                entity.Patch<TransformComponent>([&](TransformComponent& transform) { transform = placement.Transform; });
                return true;
            }

            EntityID m_entity;
            Placement m_before;
            Placement m_after;
        };

        // An entity that was made or destroyed, as it is with what is under it when this is constructed
        class ExistenceChange final : public SceneChange
        {
        public:
            enum class Kind { Created, Destroyed };

            ExistenceChange(Scene& scene, SceneID document, const AssetManager& assets, Selection& selection, ConstEntity entity, Kind kind)
                : SceneChange(scene, document), m_kind(kind), m_assets(assets), m_selection(selection), m_place(PlaceOf(scene, entity))
            {
                CopyAsRoot(entity, m_snapshot, assets.Types());

                if (const ConstEntity selected = selection.GetEntity())
                    m_selected = selected.Get<IdComponent>().Id;
            }

            bool Undo() override { return Apply(m_kind == Kind::Destroyed); }
            bool Redo() override { return Apply(m_kind == Kind::Created); }

            bool Merge(EditChange&) override { return false; }
            bool SetsValue() const override { return false; }
            bool IsNoOp() const override { return false; }
        private:
            bool Apply(bool exists)
            {
                if (!(exists ? Restore() : Destroy()))
                    return false;

                // An entity that comes back is a new one, so what was selected is found again by its id
                if (m_selection.IsEmpty())
                {
                    if (const ConstEntity selected = m_scene.FindEntity(m_selected))
                        m_selection.Select(selected);
                }

                return true;
            }

            bool Destroy()
            {
                const Entity entity = m_scene.FindEntity(m_snapshot.GetRoot().Get<IdComponent>().Id);
                if (!entity)
                    return false;

                m_scene.DestroyEntity(entity);
                return true;
            }

            bool Restore()
            {
                const Entity parent = m_scene.FindEntity(m_place.Parent);
                if (!parent)
                    return false;

                const Entity entity = CopyEntity(m_snapshot.GetRoot(), m_scene.Entities(), parent, m_assets.Types());
                m_scene.SetSiblingIndex(entity, m_place.Index);

                // An instance among it gets what its scene has again
                ExpandSceneInstances(entity, m_assets, m_document);
                return true;
            }

            Kind m_kind;
            const AssetManager& m_assets;
            Selection& m_selection;
            SceneEntities m_snapshot; // the entity as its root
            EntityPlace m_place;
            EntityID m_selected; // when it was made or destroyed
        };

        class SettingsChange final : public SceneChange
        {
        public:
            SettingsChange(Scene& scene, SceneID document, const SceneSettings& before, const SceneSettings& after)
                : SceneChange(scene, document), m_before(before), m_after(after) {}

            bool Undo() override { return Apply(m_before); }
            bool Redo() override { return Apply(m_after); }

            bool Merge(EditChange& later) override
            {
                auto* same = dynamic_cast<SettingsChange*>(&later);
                if (!same)
                    return false;

                m_after = same->m_after;
                return true;
            }

            bool SetsValue() const override { return true; }
            bool IsNoOp() const override { return m_before == m_after; }
        private:
            bool Apply(const SceneSettings& settings)
            {
                m_scene.SetSettings(settings);
                return true;
            }

            SceneSettings m_before;
            SceneSettings m_after;
        };

        std::string NameOf(std::string_view step, std::string_view verb, std::string_view what)
        {
            return step.empty() ? std::string(verb) + " " + std::string(what) : std::string(step);
        }
    }

    Entity SceneEditor::Own(ConstEntity entity)
    {
        assert((!entity.GetEntities() || entity.GetEntities() == &m_scene.Entities()) && "The entity is of another scene");
        return entity ? m_scene.GetEntity(entity.GetRaw()) : Entity{};
    }

    Entity SceneEditor::OwnParent(ConstEntity parent)
    {
        const Entity own = Own(parent);
        return own && CanAddTo(own) ? own : Entity{};
    }

    void SceneEditor::Write(Entity entity, const TypeInfo& component, AnyValue after, std::string step)
    {
        assert(IsOwn(entity, component) && "What an instance has from its scene isn't changed here");

        AnyValue before = AnyValue::CopyOf(entity.Find(component));
        m_assets.LoadReferences(after.View());

        PutComponent(entity, component, after);
        m_history.Record(std::make_unique<ComponentChange>(m_scene, m_document, entity.Get<IdComponent>().Id, component, std::move(before), std::move(after)), std::move(step));
    }

    bool SceneEditor::Edit(ConstEntity entity, const TypeInfo& component, const std::function<void(MutAnyPtr)>& change, std::string_view step)
    {
        const Entity own = Own(entity);
        if (!own || !own.Has(component))
            return false;

        AnyValue after = AnyValue::CopyOf(own.Find(component));
        assert(after && "Only a component that can be copied is edited");
        after.Patch(change);

        if (Equal(own.Find(component), after.View()))
            return false;

        Write(own, component, std::move(after), NameOf(step, "Edit", component.Name));
        return true;
    }

    void SceneEditor::Put(ConstEntity entity, AnyValue component, std::string_view step)
    {
        const Entity own = Own(entity);
        if (!own || !component)
            return;

        const TypeInfo& type = *component.Type();
        const ConstAnyPtr current = own.Find(type);

        if (current && Equal(current, component.View()))
            return;

        Write(own, type, std::move(component), NameOf(step, current ? "Edit" : "Add", type.Name));
    }

    void SceneEditor::Remove(ConstEntity entity, const TypeInfo& component, std::string_view step)
    {
        const Entity own = Own(entity);

        if (own && own.Has(component))
            Write(own, component, {}, NameOf(step, "Remove", component.Name));
    }

    std::vector<ConstEntity> SceneEditor::RecordCreated(std::span<const Entity> created, const std::string& step)
    {
        // Redo puts them back one by one, each at an index that counts the ones before it
        std::vector<Entity> inPlace(created.begin(), created.end());
        std::ranges::stable_sort(inPlace, {}, [this](Entity entity) { return m_scene.GetSiblingIndex(entity); });

        for (const Entity entity : inPlace)
            m_history.Record(std::make_unique<ExistenceChange>(m_scene, m_document, m_assets, m_selection, entity, ExistenceChange::Kind::Created), step);

        return { created.begin(), created.end() };
    }

    ConstEntity SceneEditor::Create(std::string name, ConstEntity parent)
    {
        const Entity under = OwnParent(parent);
        if (!under)
            return {};

        const Entity created = m_scene.CreateEntity(name, under);
        return RecordCreated({ &created, 1 }, "Create " + name).front();
    }

    ConstEntity SceneEditor::CreateInstance(SceneID source, ConstEntity parent)
    {
        const Entity under = OwnParent(parent);
        if (!under)
            return {};

        // What it shows is the scene's own entities, so it has to be imported to copy them
        m_assets.Load(source);

        const Entity created = CreateSceneInstance(source, m_scene, under, m_assets, m_document);
        if (!created)
            return {};

        return RecordCreated({ &created, 1 }, "Create " + created.Get<NameComponent>().Name).front();
    }

    std::vector<ConstEntity> SceneEditor::Duplicate(std::span<const ConstEntity> entities)
    {
        // A copy goes next to what it is of, which inside an instance is its scene's
        if (std::ranges::any_of(entities, [](ConstEntity entity) { return entity && entity.Has<InstancedComponent>(); }))
            return {};

        return RecordCreated(scene_fragments::Duplicate(m_scene, entities, m_assets, m_document), "Duplicate");
    }

    std::vector<ConstEntity> SceneEditor::Paste(std::string_view text, ConstEntity parent, size_t index)
    {
        const Entity under = OwnParent(parent);
        if (!under)
            return {};

        return RecordCreated(scene_fragments::Paste(text, m_scene, under, index, m_assets, m_document), "Paste");
    }

    void SceneEditor::Destroy(ConstEntity entity)
    {
        const Entity own = Own(entity);
        if (!own || own == m_scene.GetRoot())
            return;

        assert(!own.Has<InstancedComponent>() && "What is inside an instance is its scene's");

        // While it is still there to be copied
        m_history.Record(std::make_unique<ExistenceChange>(m_scene, m_document, m_assets, m_selection, own, ExistenceChange::Kind::Destroyed), "Delete");
        m_scene.DestroyEntity(own);
    }

    bool SceneEditor::Place(ConstEntity entity, ConstEntity parent, size_t index)
    {
        const Entity own = Own(entity);
        const Entity under = OwnParent(parent);
        if (!own || !under || own == m_scene.GetRoot())
            return false;

        assert(!own.Has<InstancedComponent>() && "What is inside an instance is its scene's");

        const auto placement = [&] { return Placement{ PlaceOf(m_scene, own), own.Get<TransformComponent>() }; };

        Placement before = placement();
        if (!m_scene.Move(own, under, index))
            return false;

        Placement after = placement();
        if (before.Place == after.Place)
            return true;

        const char* step = before.Place.Parent == after.Place.Parent ? "Reorder" : "Reparent";
        m_history.Record(std::make_unique<PlaceChange>(m_scene, m_document, own.Get<IdComponent>().Id, std::move(before), std::move(after)), step);
        return true;
    }

    void SceneEditor::SetSettings(const SceneSettings& settings)
    {
        const SceneSettings before = m_scene.GetSettings();
        if (settings == before)
            return;

        m_scene.SetSettings(settings);
        m_history.Record(std::make_unique<SettingsChange>(m_scene, m_document, before, settings), "Edit Scene Settings");
    }
}
