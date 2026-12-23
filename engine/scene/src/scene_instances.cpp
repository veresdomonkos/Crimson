#include "crimson/scene/scene_instances.hpp"

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include "crimson/core/log.hpp"
#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/component_types.hpp"
#include "crimson/scene/entity_copy.hpp"
#include "crimson/types/type_registry.hpp"
#include "scene_internal.hpp"

namespace crimson
{
    namespace
    {
        // Expanding the instances of one scene, with the chain of scenes it is inside of
        struct Expansion
        {
            const AssetManager& Assets;
            std::vector<SceneID> Chain;

            Expansion(const AssetManager& assets, SceneID owner) : Assets(assets)
            {
                if (owner)
                    Chain.push_back(owner);
            }

            // Gives the instance what the root of the source has besides its own values, and what is under it
            void Expand(Entity instance, SceneID source)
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

                const ConstEntity root = asset->Entities.GetRoot();

                // A root that is an instance itself has everything from its own source
                if (const auto* placed = root.TryGet<SceneInstanceComponent>())
                    Expand(instance, placed->Scene);
                else
                    CopyRoot(root, instance);

                Chain.pop_back();
            }

            void CopyRoot(ConstEntity root, Entity instance)
            {
                const EntityID id = instance.Get<IdComponent>().Id;
                std::vector<Entity> copies{ instance };

                CopySceneComponents(root, instance, Assets.Types());

                for (const entt::entity child : root.Get<RelationshipComponent>().Children)
                    CopyInstanced(root.GetEntities()->GetEntity(child), instance, id, copies);

                // Once all of them are there, as they can refer to a later one, and to one in a nested instance
                std::unordered_map<EntityID, EntityID> ids{ { root.Get<IdComponent>().Id, id } };
                AddIdsUnder(instance, {}, ids);

                RetargetEntities(copies, Assets.Types(), [&](EntityID named)
                {
                    // One that names nothing in its scene has to name nothing here, and not an entity that happens to have its id
                    const auto found = ids.find(named);
                    return found != ids.end() ? found->second : InstancedEntityId(id, named);
                });
            }

            // Makes the source's copy, with what is under it, for the instance with the id, and adds each to the copies. Not a
            // nested instance, whose components are of another scene, which has their references followed already.
            void CopyInstanced(ConstEntity source, Entity parent, EntityID instance, std::vector<Entity>& copies)
            {
                const EntityID sourceId = source.Get<IdComponent>().Id;

                const Entity copy = CopyEntityAlone(source, InstancedEntityId(instance, sourceId), *parent.GetEntities(), parent, Assets.Types());
                SceneInternal::Registry(*parent.GetEntities()).emplace<InstancedComponent>(copy.GetRaw(), sourceId);

                if (const auto* nested = copy.TryGet<SceneInstanceComponent>())
                {
                    Expand(copy, nested->Scene);
                    return;
                }

                copies.push_back(copy);

                for (const entt::entity child : source.Get<RelationshipComponent>().Children)
                    CopyInstanced(source.GetEntities()->GetEntity(child), copy, instance, copies);
            }
        };

        // The instances at and under the entity, not those inside one
        void CollectInstances(Entity under, std::vector<Entity>& instances)
        {
            if (under.Has<SceneInstanceComponent>())
            {
                instances.push_back(under);
                return;
            }

            for (const entt::entity child : under.Get<RelationshipComponent>().Children)
                CollectInstances(under.GetEntities()->GetEntity(child), instances);
        }

        // Whether an instance of the scene has what it has from one of the scenes, which is the scene itself, or what its root is
        // an instance of
        bool ComesFrom(SceneID scene, std::span<const AssetID> sources, const AssetManager& assets)
        {
            std::vector<SceneID> visited;

            while (scene && std::ranges::find(visited, scene) == visited.end())
            {
                if (std::ranges::find(sources, AssetID(scene)) != sources.end())
                    return true;

                visited.push_back(scene);

                const SceneAsset* asset = assets.Find(scene);
                const auto* placed = asset ? asset->Entities.GetRoot().TryGet<SceneInstanceComponent>() : nullptr;
                scene = placed ? placed->Scene : SceneID{};
            }

            return false;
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

    void ExpandSceneInstances(Entity under, const AssetManager& assets, SceneID owner)
    {
        // Collected first, as expanding adds entities
        std::vector<Entity> instances;
        CollectInstances(under, instances);

        Expansion expansion(assets, owner);

        for (const Entity instance : instances)
        {
            EmptySceneInstance(instance, assets.Types());
            expansion.Expand(instance, instance.Get<SceneInstanceComponent>().Scene);
        }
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

        const std::string name = std::filesystem::path(info->Path).stem().string();
        const Entity entity = scene.CreateEntity(name, parent);
        SceneInternal::Registry(scene.Entities()).emplace<SceneInstanceComponent>(entity.GetRaw(), source);

        if (const SceneAsset* asset = assets.Find(source))
        {
            CopyInlineComponents(asset->Entities.GetRoot(), entity, assets.Types());
            entity.Patch<NameComponent>([&](NameComponent& component) { component.Name = name; });
        }

        Expansion(assets, owner).Expand(entity, source);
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
            {
                for (const auto [handle, instance] : loaded->Entities.View<SceneInstanceComponent>().each())
                    pending.push_back(instance.Scene);
            }
        }

        return false;
    }

    void EmptySceneInstance(Entity instance, const TypeRegistry& types)
    {
        SceneEntities& entities = *instance.GetEntities();

        // Each child removes itself from this list, so it needs a copy
        const std::vector<entt::entity> children = instance.Get<RelationshipComponent>().Children;
        for (const entt::entity child : children)
            entities.Destroy(entities.GetEntity(child));

        for (const TypeInfo& type : Components(types))
        {
            if (!type.InlineInFile)
                instance.Remove(type);
        }

        SceneInternal::Registry(entities).remove<UnknownComponents>(instance.GetRaw());
    }

    void EmptySceneInstancesOf(Scene& scene, std::span<const AssetID> removed, const AssetManager& assets)
    {
        std::vector<Entity> emptied;

        for (const auto [handle, instance] : scene.View<SceneInstanceComponent>().each())
        {
            if (ComesFrom(instance.Scene, removed, assets))
                emptied.push_back(scene.GetEntity(handle));
        }

        for (const Entity instance : emptied)
        {
            // It can be inside of another one that was just emptied
            if (instance)
                EmptySceneInstance(instance, assets.Types());
        }
    }
}
