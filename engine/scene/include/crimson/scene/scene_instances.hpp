#pragma once
#include <span>

#include "crimson/assets/asset_manager.hpp"
#include "crimson/scene/scene_asset.hpp"
#include "crimson/scene/entity.hpp"

namespace crimson
{
    // How far the entity is from the root of its scene, moved to the instance: the id that `source`, an entity of the file whose
    // root is `root`, has in an instance of that file with the id `instance`. The same call turns it back. Everything in an
    // instance, however deep, is moved by the same amount, so making a scene of entities and unpacking one change no id. It is
    // part of the file format and never changes, as references are saved with it.
    [[nodiscard]] EntityID InstancedEntityId(EntityID instance, EntityID root, EntityID source);

    // Makes each instance at and under the entity what its scene is now. An instance is the root of its scene, but for the
    // name, transform and active flag, which are its own: it gets the root's other components, and copies of what is under the
    // root, marked as instanced, with the instances in those expanded the same way. A reference is followed with the ids of the
    // file it is written in. So one that comes from the scene is to the copy in the same instance, also one among a nested
    // instance's own values, and one among this instance's own stays, as it names an entity of the scene it is placed in. The
    // scenes the instances use have to be loaded (Load of the scene loads them, as instances are references). The owner is the
    // scene being expanded, if it has a file, so that a scene containing itself stops instead of going on forever.
    void ExpandSceneInstances(Entity under, const AssetManager& assets, SceneID owner);

    // A new instance of a scene under the parent, expanded. It is named after its file, and starts with the transform and active
    // flag of its scene's root, whose references are to the entities in it. Invalid if the source uses the owner, as that would
    // be a loop.
    Entity CreateSceneInstance(SceneID source, Entity parent, const AssetManager& assets, SceneID owner);

    // An ordinary entity becomes an instance of the scene, which has to be loaded. It keeps its id, place, name, transform
    // and active flag, and what else it had is replaced by what the scene has.
    void MakeSceneInstance(Entity entity, SceneID source, const AssetManager& assets, SceneID owner);

    // The opposite, for an expanded instance: what came from its scene is the entity's own, with the ids it has. Only one
    // level is unpacked, so a nested instance stays one, and an instance of a scene whose root is an instance becomes one of
    // that scene.
    void UnpackSceneInstance(Entity instance, const AssetManager& assets);

    // Takes away what the entity has besides its inline values, with everything under it. An instance keeps its reference,
    // for it to be back when it is expanded again, and its name, transform and active flag.
    void RemoveContent(Entity entity, const TypeRegistry& types);

    // Puts in what another entity has besides its inline values, in place of what the entity had, with the instances expanded
    void ReplaceContent(Entity entity, ConstEntity with, const AssetManager& assets, SceneID owner);

    // Whether a scene has an instance of another one, at any depth, or is that one. Only scenes that are loaded are looked into.
    [[nodiscard]] bool SceneUses(SceneID scene, SceneID used, const AssetManager& assets);

    // Empties the instances of the scenes that went away, and those of a scene whose root is one of these instances, at any
    // depth, as what they have comes from there too
    void EmptySceneInstancesOf(Scene& scene, std::span<const AssetID> removed, const AssetManager& assets);
}
