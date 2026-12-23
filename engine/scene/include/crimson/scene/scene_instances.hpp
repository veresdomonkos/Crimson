#pragma once
#include <unordered_map>

#include "crimson/assets/asset_manager.hpp"
#include "crimson/scene/scene_asset.hpp"
#include "crimson/scene/entity.hpp"

namespace crimson
{
    // The id that an entity of an instance has in the scene the instance is in: its id in its own scene's file, with bits
    // flipped that follow from the id the instance has here. So the same call turns it back, which unpacking an instance and
    // making a scene of entities need. It is part of the file format and never changes, as references are saved with it. The
    // nearest instance is what counts, so what is in a nested one keeps its id when the outer one is no instance any more.
    [[nodiscard]] EntityID InstancedEntityId(EntityID instance, EntityID source);

    // Adds which id each entity under an expanded instance had where the instance's own id was `before`, and the id it has
    // here. An empty `before` is for the instance's own scene, where its entities have the ids of the file.
    void AddIdsUnder(ConstEntity instance, EntityID before, std::unordered_map<EntityID, EntityID>& ids);

    // Gives each instance in the scene that has nothing under it yet the entities of its scene, copied under it and marked
    // as instanced, with the instances in those expanded the same way. A reference in them to an entity of their own scene
    // is to the copy in the same instance. The scenes the instances use have to be loaded (Load of the scene loads them, as
    // instances are references). The owner is the scene being expanded, if it has a file, so that a scene containing itself
    // stops instead of going on forever.
    void ExpandSceneInstances(Scene& scene, const AssetManager& assets, SceneID owner);

    // A new instance of a scene, named after its file, and expanded. Invalid if the source uses the owner, as that would
    // be a loop.
    Entity CreateSceneInstance(SceneID source, Scene& scene, ConstEntity parent, const AssetManager& assets, SceneID owner);

    // Whether a scene has an instance of another one, at any depth, or is that one. Only scenes that are loaded are looked into.
    [[nodiscard]] bool SceneUses(SceneID scene, SceneID used, const AssetManager& assets);

    // Its source went away, so what came from it goes too. The entity keeps the reference, for the instance to be back
    // when the source is and the scene is opened again.
    void EmptySceneInstance(ConstEntity instance, Scene& scene);
}
