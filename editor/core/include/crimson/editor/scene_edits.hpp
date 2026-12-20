#pragma once
#include <cstddef>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <crimson/scene/scene_asset.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/scene_entities.hpp>
#include <crimson/scene/scene_observer.hpp>
#include <crimson/types/any_value.hpp>

#include "crimson/editor/edit_history.hpp"

namespace crimson
{
    class AssetManager;
}

namespace crimson::editor
{
    // One entity as an edit found it or left it, as a copy of it that has nothing else to do with the scene. What is under
    // it is in the copy only when it was deleted, as only then it comes back with it.
    struct EntityState
    {
        SceneEntities Snapshot; // the entity as its one root
        EntityID Parent;        // invalid for a root
        size_t Index = 0;       // among its siblings

        // The entity the snapshot is of
        [[nodiscard]] Entity Root() { return Entity(Snapshot.GetRoots().front(), &Snapshot); }
    };

    // A component's value, which is empty where the entity didn't have the component
    struct ComponentValue
    {
        const TypeInfo* Type = nullptr;
        AnyValue Value;
    };

    // Where an entity is: the parent it has and its place among its siblings
    struct EntityPlace
    {
        EntityID Parent; // invalid for a root
        size_t Index = 0;

        bool operator==(const EntityPlace&) const = default;
    };

    // What an edit did to one entity: made it, deleted it, or changed its place or the components it touched. Only what really
    // changed is in the last.
    struct EntityChange
    {
        enum class Kind { Changed, Created, Destroyed };

        EntityID Id;
        Kind What = Kind::Changed;
        std::optional<EntityState> State; // created: the entity as it was made. Destroyed: as it was, with what was under it.

        std::vector<ComponentValue> BeforeComponents;
        std::vector<ComponentValue> AfterComponents; // of the same types in the same order
        std::optional<std::pair<EntityPlace, EntityPlace>> Place; // before and after
    };

    // The scene's part of the edit history, by the writes the scene tells of, as Unity's Undo.RecordObject does it. The
    // scene says what it is about to change before it does, and the history's Commit takes what did change once the edit is
    // done. A step keeps the values of what was touched rather than what was done to them, so an edit that changes
    // something back isn't a step. The steps say which scene they are of, and the history knows from that whether it is saved.
    //
    // Undo and redo write to the scene through the same public writes, which it ignores while it applies a step.
    class SceneEdits final : public EditSource, public SceneObserver
    {
    public:
        explicit SceneEdits(AssetManager& assets);
        ~SceneEdits() override;

        SceneEdits(const SceneEdits&) = delete;
        SceneEdits& operator=(const SceneEdits&) = delete;

        // The scene the edits are of, which is told to report to it, and the asset it is open from. The scene has to be where
        // it is while the edits are about, and outlive them, which let go of it when they are destroyed. Anything recorded and
        // not taken before is forgotten. An empty id is a scene with no asset. The scene it was of before is only forgotten.
        void SetScene(Scene& scene, SceneID id);

        // Which entity is selected, as it changes. The step takes what it was before its first write, for undo to select it again.
        void RecordSelection(EntityID selected) { m_selected = selected; }

        // The entity that was selected before the step that was undone or redone last, once
        [[nodiscard]] EntityID TakeRestoredSelection() { return std::exchange(m_restoredSelection, {}); }

        void Collect(std::vector<std::unique_ptr<EditChange>>& changes) override;
        void Discard() override;

        void BeforeComponentWrite(Entity entity, const TypeInfo& component) override;
        void BeforePlaceWrite(Entity entity) override;
        void AfterCreate(Entity entity) override;
        void BeforeDestroy(Entity entity) override;
        void BeforeSettingsWrite() override;
    private:
        class Change;
        class Applying;

        enum class Kind { Changed, Created, Recorded };

        // What is known of an entity since the step began. One that is deleted has what it did until then recorded at its
        // place in the step, and its deletion after it, so undo walks back through the same order the writes came in.
        struct Pending
        {
            EntityID Id;
            Kind What = Kind::Changed;

            std::vector<ComponentValue> Components;  // changed: each component touched, as it was before the first write
            std::optional<EntityPlace> Place;        // changed: where it was before the first move
            EntityChange Recorded;                   // recorded: what it did, which is done
        };

        [[nodiscard]] EntityState Capture(Entity entity, bool withChildren);
        [[nodiscard]] EntityPlace PlaceOf(Entity entity);
        [[nodiscard]] Pending* FindPending(EntityID id);
        [[nodiscard]] bool IsCreated(EntityID id);

        // What a changed entity is now against what it was, which is nothing if it is as it was
        [[nodiscard]] std::optional<EntityChange> Finish(Pending& pending, Entity entity);

        // Captures the entity and what is under it as they are now, for their deletion to be undone
        void CaptureDestroy(Entity entity);

        // Whether the pending entry is of one of the entities, which the step isn't done with as it is a record
        [[nodiscard]] static bool IsUnder(const Pending& pending, const std::vector<EntityID>& entities);

        // What the step did to the entities that are deleted is undone after they are back, in the order it was done, so
        // each is recorded at its place, and the ones made in the step aren't in what comes back
        void FoldPending(EntityState& state, const std::vector<EntityID>& deleted);

        // The first thing the step knows about the entity, which is a change unless it was made in the step
        [[nodiscard]] Pending* Touch(Entity entity);

        // Marks the step as begun, with the selection it began with
        void Begin();

        // Puts the entity there, unless it is, with what was under it
        void Restore(EntityID id, EntityState& state);
        void ApplyChange(EntityChange& change, bool forward);

        // Stops listening to the scene, for before the edits are gone
        void Detach();

        AssetManager& m_assets;
        Scene* m_scene = nullptr;
        SceneID m_sceneId;

        std::vector<Pending> m_pending;
        std::optional<SceneSettings> m_settingsBefore;
        bool m_begun = false;
        bool m_applying = false;
        EntityID m_selected;       // as it is now
        EntityID m_selectedBefore; // as it was when the step began
        EntityID m_restoredSelection;
    };
}
