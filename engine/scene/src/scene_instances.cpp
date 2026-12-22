#include "crimson/scene/scene_instances.hpp"

#include <algorithm>
#include <filesystem>
#include <vector>

#include "crimson/core/log.hpp"
#include "crimson/types/type_registry.hpp"
#include "crimson/scene/entity_copy.hpp"
#include "scene_internal.hpp"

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
            void Expand(ConstEntity instance, SceneID source)
            {
                if (std::ranges::find(Chain, source) != Chain.end())
                {
                    const AssetInfo* info = Assets.Database().GetInfo(source);
                    LOG_ERROR("[Scene] {} contains itself, so that instance stays empty", info ? info->Path : "A scene");
                    return;
                }

                const SceneAsset* asset = Assets.Find(source);
                if (!asset)
                    return;

                Chain.push_back(source);

                for (const entt::entity root : asset->Entities.GetRoots())
                    CopyInstanced(asset->Entities, root, instance);

                Chain.pop_back();
            }

            // What is under an instance in the source is its own copy, so only what the source has itself is copied
            void CopyInstanced(const SceneEntities& source, entt::entity from, ConstEntity parent)
            {
                if (source.Has<InstancedComponent>(from))
                    return;

                // What is inside an instance is worked out from its scene, so it isn't an edit
                const Entity copy = SceneInternal::CopyEntityDerived(source, from, Target.Entities(), parent, Assets.Types(), false);
                SceneInternal::Registry(Target.Entities()).emplace<InstancedComponent>(copy.GetRaw());

                if (const auto* nested = copy.TryGet<SceneInstanceComponent>())
                    Expand(copy, nested->Scene);

                const std::vector<entt::entity> children = source.Get<RelationshipComponent>(from).Children;

                for (const entt::entity child : children)
                    CopyInstanced(source, child, copy);
            }
        };

        void CollectInstances(const SceneEntities& entities, std::vector<SceneID>& instances)
        {
            for (const auto [handle, instance] : entities.View<SceneInstanceComponent>().each())
                instances.push_back(instance.Scene);
        }
    }

    void ExpandSceneInstances(Scene& scene, const AssetManager& assets, SceneID owner)
    {
        // Collected first, as expanding adds entities
        std::vector<ConstEntity> instances;

        for (const auto [handle, instance] : scene.View<SceneInstanceComponent>(entt::exclude<InstancedComponent>).each())
        {
            if (scene.Entities().Get<RelationshipComponent>(handle).Children.empty())
                instances.push_back(scene.GetEntity(handle));
        }

        Expansion expansion{ scene, assets, {} };

        if (owner)
            expansion.Chain.push_back(owner);

        for (const ConstEntity instance : instances)
            expansion.Expand(instance, instance.Get<SceneInstanceComponent>().Scene);
    }

    Entity CreateSceneInstance(SceneID source, Scene& scene, ConstEntity parent, const AssetManager& assets, SceneID owner)
    {
        const AssetInfo* info = assets.Database().GetInfo(source);
        if (!info || info->Type != &TypeOf<SceneAsset>())
            return {};

        if (owner && SceneUses(source, owner, assets))
        {
            LOG_ERROR("[Scene] Can't put {} in here, as it would then contain itself", info->Path);
            return {};
        }

        const Entity entity = scene.CreateEntity(std::filesystem::path(info->Path).stem().string(), parent);
        SceneInternal::Registry(scene.Entities()).emplace<SceneInstanceComponent>(entity.GetRaw(), source);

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

            if (const SceneAsset* loaded = assets.Find(current))
                CollectInstances(loaded->Entities, pending);
        }

        return false;
    }

    void EmptySceneInstance(ConstEntity instance, Scene& scene)
    {
        // Each child removes itself from this list, so it needs a copy
        const std::vector<entt::entity> children = instance.Get<RelationshipComponent>().Children;
        for (const entt::entity child : children)
            SceneInternal::Destroy(scene.Entities(), scene.GetEntity(child));
    }
}
