#pragma once
#include <span>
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
    // here. An empty `before` is for the instance's own scene, where its entities have the ids of the file. The instance itself
    // isn't added: it is the root of its scene, but its id here is its own.
    void AddIdsUnder(ConstEntity instance, EntityID before, std::unordered_map<EntityID, EntityID>& ids);

    // Makes each instance at and under the entity what its scene is now. An instance is the root of its scene, but for the
    // name, transform and active flag, which are its own: it gets the root's other components, and copies of what is under the
    // root, marked as instanced, with the instances in those expanded the same way. A reference is followed with the ids of the
    // file it is written in. So one that comes from the scene is to the copy in the same instance, also one among a nested
    // instance's own values, and one among this instance's own stays, as it names an entity of the scene it is placed in. The
    // scenes the instances use have to be loaded (Load of the scene loads them, as instances are references). The owner is the
    // scene being expanded, if it has a file, so that a scene containing itself stops instead of going on forever.
    void ExpandSceneInstances(Entity under, const AssetManager& assets, SceneID owner);

    // A new instance of a scene, expanded. It is named after its file, and starts with the transform and active flag of its
    // scene's root, whose references are to the entities in it. Invalid if the source uses the owner, as that would be a loop.
    Entity CreateSceneInstance(SceneID source, Scene& scene, ConstEntity parent, const AssetManager& assets, SceneID owner);

    // Whether a scene has an instance of another one, at any depth, or is that one. Only scenes that are loaded are looked into.
    [[nodiscard]] bool SceneUses(SceneID scene, SceneID used, const AssetManager& assets);

    // Takes away what came from its source. The entity keeps the reference, for the instance to be back when it is expanded
    // again, and its name, transform and active flag.
    void EmptySceneInstance(Entity instance, const TypeRegistry& types);

    // Empties the instances of the scenes that went away, and those of a scene whose root is one of these instances, at any
    // depth, as what they have comes from there too
    void EmptySceneInstancesOf(Scene& scene, std::span<const AssetID> removed, const AssetManager& assets);
}
