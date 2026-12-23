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

                const EntityID id = instance.Get<IdComponent>().Id;
                std::vector<Entity> copies;

                for (const entt::entity root : asset->Entities.GetRoots())
                    CopyInstanced(asset->Entities.GetEntity(root), instance, id, copies);

                Chain.pop_back();

                // Once all of them are there, as they can refer to a later one, and to one in a nested instance
                std::unordered_map<EntityID, EntityID> ids;
                AddIdsUnder(instance, {}, ids);

                RetargetEntities(copies, Assets.Types(), [&](EntityID named)
                {
                    // One that names nothing in its scene has to name nothing here, and not an entity that happens to have its id
                    const auto found = ids.find(named);
                    return found != ids.end() ? found->second : InstancedEntityId(id, named);
                });
            }

            // Makes the source's copy, with what is under it, for the instance with the id, and adds each to the copies
            void CopyInstanced(ConstEntity source, ConstEntity parent, EntityID instance, std::vector<Entity>& copies)
            {
                const EntityID sourceId = source.Get<IdComponent>().Id;

                const Entity copy = CopyEntityAlone(source, InstancedEntityId(instance, sourceId), Target.Entities(), parent, Assets.Types());
                SceneInternal::Registry(Target.Entities()).emplace<InstancedComponent>(copy.GetRaw(), sourceId);
                copies.push_back(copy);

                if (const auto* nested = copy.TryGet<SceneInstanceComponent>())
                    Expand(copy, nested->Scene);

                const std::vector<entt::entity> children = source.Get<RelationshipComponent>().Children;

                for (const entt::entity child : children)
                    CopyInstanced(source.GetEntities()->GetEntity(child), copy, instance, copies);
            }
        };

        void CollectInstances(const SceneEntities& entities, std::vector<SceneID>& instances)
        {
            for (const auto [handle, instance] : entities.View<SceneInstanceComponent>().each())
                instances.push_back(instance.Scene);
        }
    }

    EntityID InstancedEntityId(EntityID instance, EntityID source)
    {
        // Hashed, as two instances and their entities can have ids that are alike
        AssetID mask = AssetID::FromName(instance.Uuid, "entities");

        // The version and the variant of the source's UUID stay
        mask.Bytes[6] &= 0x0f;
        mask.Bytes[8] &= 0x3f;

        for (size_t i = 0; i < mask.Bytes.size(); ++i)
            source.Uuid.Bytes[i] ^= mask.Bytes[i];

        return source;
    }

    void AddIdsUnder(ConstEntity instance, EntityID before, std::unordered_map<EntityID, EntityID>& ids)
    {
        for (const entt::entity handle : instance.Get<RelationshipComponent>().Children)
        {
            const ConstEntity child = instance.GetEntities()->GetEntity(handle);

            // What a game put there has no id in the file
            const auto* instanced = child.TryGet<InstancedComponent>();
            if (!instanced)
                continue;

            const EntityID old = before ? InstancedEntityId(before, instanced->Source) : instanced->Source;
            ids.emplace(old, child.Get<IdComponent>().Id);

            // What is in a nested instance has its ids from that one's
            AddIdsUnder(child, child.Has<SceneInstanceComponent>() ? old : before, ids);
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
            scene.DestroyEntity(scene.GetEntity(child));
    }
}
