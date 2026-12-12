#include "crimson/scene/scene_instances.hpp"

#include <algorithm>
#include <filesystem>
#include <vector>

#include "crimson/core/log.hpp"
#include "crimson/scene/component_registry.hpp"
#include "crimson/scene/entity_copy.hpp"

namespace crimson
{
    namespace
    {
        // Expanding the instances of one scene, with the chain of scenes it is inside of
        struct Expansion
        {
            Scene& Target;
            const AssetManager& Assets;
            std::vector<SceneID> Chain;

            // Copies the entities of the source under the instance
            void Expand(Entity instance, SceneID source)
            {
                if (std::ranges::find(Chain, source) != Chain.end())
                {
                    const AssetInfo* info = Assets.Database().GetInfo(source);
                    LOG_ERROR("[Scene] {} contains itself, so that instance stays empty", info ? info->Path : "A scene");
                    return;
                }

                const Scene* scene = Assets.Find(source);
                if (!scene)
                    return;

                Chain.push_back(source);

                for (const entt::entity root : scene->Entities().GetRoots())
                    CopyInstanced(scene->Entities(), root, instance);

                Chain.pop_back();
            }

            // What is under an instance in the source is its own copy, so only what the source has itself is copied
            void CopyInstanced(const SceneEntities& source, entt::entity from, Entity parent)
            {
                const entt::registry& registry = source.GetRegistry();

                if (registry.all_of<InstancedComponent>(from))
                    return;

                const Entity copy = CopyEntity(source, from, Target.Entities(), parent, Assets.Components(), false);
                copy.GetRegistry().emplace<InstancedComponent>(copy.GetHandle()); // empty, so AddComponent has no reference to give

                if (const auto* nested = copy.TryGetComponent<SceneInstanceComponent>())
                    Expand(copy, nested->Scene);

                const std::vector<entt::entity> children = registry.get<RelationshipComponent>(from).Children;

                for (const entt::entity child : children)
                    CopyInstanced(source, child, copy);
            }
        };

        void CollectInstances(const Scene& scene, std::vector<SceneID>& instances)
        {
            for (const auto [handle, instance] : scene.GetRegistry().view<const SceneInstanceComponent>().each())
                instances.push_back(instance.Scene);
        }
    }

    void ExpandSceneInstances(Scene& scene, const AssetManager& assets, SceneID owner)
    {
        // Collected first, as expanding adds entities
        std::vector<Entity> instances;

        for (const auto [handle, instance] : scene.GetRegistry().view<SceneInstanceComponent>(entt::exclude<InstancedComponent>).each())
        {
            if (scene.GetRegistry().get<RelationshipComponent>(handle).Children.empty())
                instances.push_back(scene.GetEntity(handle));
        }

        Expansion expansion{ scene, assets, {} };

        if (owner)
            expansion.Chain.push_back(owner);

        for (const Entity instance : instances)
            expansion.Expand(instance, instance.GetComponent<SceneInstanceComponent>().Scene);
    }

    Entity CreateSceneInstance(SceneID source, Scene& scene, Entity parent, const ComponentRegistry&, const AssetManager& assets, SceneID owner)
    {
        const AssetInfo* info = assets.Database().GetInfo(source);
        if (!info || !info->Type.Is<Scene>())
            return {};

        if (owner && SceneUses(source, owner, assets))
        {
            LOG_ERROR("[Scene] Can't put {} in here, as it would then contain itself", info->Path);
            return {};
        }

        const Entity entity = scene.CreateEntity(std::filesystem::path(info->Path).stem().string(), parent);
        entity.AddComponent<SceneInstanceComponent>(source);

        Expansion expansion{ scene, assets, {} };

        if (owner)
            expansion.Chain.push_back(owner);

        expansion.Expand(entity, source);
        return entity;
    }

    bool SceneUses(SceneID scene, SceneID used, const AssetManager& assets)
    {
        std::vector<SceneID> visited;
        std::vector<SceneID> pending = { scene };

        while (!pending.empty())
        {
            const SceneID current = pending.back();
            pending.pop_back();

            if (current == used)
                return true;

            if (std::ranges::find(visited, current) != visited.end())
                continue;

            visited.push_back(current);

            if (const Scene* loaded = assets.Find(current))
                CollectInstances(*loaded, pending);
        }

        return false;
    }

    void EmptySceneInstance(Entity instance, Scene& scene)
    {
        // Each child removes itself from this list, so it needs a copy
        const std::vector<entt::entity> children = instance.GetComponent<RelationshipComponent>().Children;
        for (const entt::entity child : children)
            scene.DestroyEntity(scene.GetEntity(child));
    }
}
