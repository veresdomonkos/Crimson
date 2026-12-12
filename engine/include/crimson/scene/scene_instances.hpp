#pragma once
#include "crimson/asset_manager/asset_manager.hpp"
#include "crimson/asset_manager/assets/scene.hpp"
#include "crimson/scene/entity.hpp"

namespace crimson
{
    class ComponentRegistry;

    // Gives each instance in the scene that has nothing under it yet the entities of its scene, copied under it and marked
    // as instanced, with the instances in those expanded the same way. The scenes the instances use have to be loaded (Load
    // of the scene loads them, as instances are references). The owner is the scene being expanded, if it has a file, so
    // that a scene containing itself stops instead of going on forever.
    void ExpandSceneInstances(Scene& scene, const AssetManager& assets, SceneID owner);

    // A new instance of a scene, named after its file, and expanded. Invalid if the source uses the owner, as that would
    // be a loop.
    Entity CreateSceneInstance(SceneID source, Scene& scene, Entity parent, const ComponentRegistry& components, const AssetManager& assets, SceneID owner);

    // Whether a scene has an instance of another one, at any depth, or is that one. Only scenes that are loaded are looked into.
    [[nodiscard]] bool SceneUses(SceneID scene, SceneID used, const AssetManager& assets);

    // Its source went away, so what came from it goes too. The entity keeps the reference, for the instance to be back
    // when the source is and the scene is opened again.
    void EmptySceneInstance(Entity instance, Scene& scene);
}
