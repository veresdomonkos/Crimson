#pragma once
#include <cstddef>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <crimson/asset_manager/assets/scene.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/scene_entities.hpp>

#include "crimson_editor/edit_history.hpp"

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

    // No Before for an entity the edit created, no After for one it deleted
    struct EntityChange
    {
        EntityID Id;
        std::optional<EntityState> Before;
        std::optional<EntityState> After;
    };

    // The scene's part of the edit history, by the entities each edit changed, as Unity's Undo.RecordObject does it. Code
    // that changes the scene records what it is about to change, and the history's Commit takes what did change once the
    // edit is done. A step keeps the entities' states rather than what was done to them, so an edit that wasn't recorded
    // only means that one can't be undone. A step that changes anything marks the scene as edited, and so does undoing and
    // redoing it.
    class SceneEdits final : public EditSource
    {
    public:
        explicit SceneEdits(AssetManager& assets);

        // The scene the edits are of, which is an asset the manager has, so it is where it is while the edits are
        // about. Anything recorded and not taken before is forgotten. An empty id is a scene with no asset, which nothing marks.
        void SetScene(Scene& scene, SceneID id);

        // Before changing an entity. Only its first state in a step counts, so recording it again is cheap.
        // Entities inside instances are left out, as they can't be changed.
        void Record(Entity entity);

        // After creating an entity
        void RecordCreated(Entity entity);

        // Before destroying an entity, which comes back with what is under it
        void RecordDestroy(Entity entity);

        // Before changing the settings
        void RecordSettings();

        // The entity that is selected before the edit, for undo to select again
        void RecordSelection(EntityID selected) { m_selected = selected; }

        // The entity that was selected before the step that was undone or redone last, once
        [[nodiscard]] EntityID TakeRestoredSelection() { return std::exchange(m_restoredSelection, {}); }

        void Collect(std::vector<std::unique_ptr<EditChange>>& changes) override;
        void Discard() override;

        // The entities recorded and not taken yet are the ones that refer to assets, as the settings don't
        void RetargetReferences(const RefRetarget& retarget) override;
    private:
        class Change;

        struct Pending
        {
            EntityID Id;
            std::optional<EntityState> Before;
            bool Destroyed = false;
        };

        [[nodiscard]] EntityState Capture(Entity entity, bool withChildren);
        [[nodiscard]] Pending* FindPending(EntityID id);
        void Apply(EntityID id, std::optional<EntityState>& state);

        // Marks the scene as edited, as the manager keeps it
        void MarkScene();

        AssetManager& m_assets;
        Scene* m_scene = nullptr;
        SceneID m_sceneId;

        std::vector<Pending> m_pending;
        std::optional<SceneSettings> m_settingsBefore;
        EntityID m_selected;
        EntityID m_restoredSelection;
    };
}
