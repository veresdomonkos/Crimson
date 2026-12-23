#include "crimson/scene/scene_instances.hpp"

#include <algorithm>
#include <filesystem>
#include <string>
#include <utility>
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
        // What the ids in the file of a scene are here, where the scene's root is the instance
        EntityRetarget IntoInstance(ConstEntity root, ConstEntity instance)
        {
            return [id = instance.Get<IdComponent>().Id, rootId = root.Get<IdComponent>().Id](EntityID named)
            {
                return InstancedEntityId(id, rootId, named);
            };
        }

        std::string NameOf(ConstEntity entity)
        {
            const auto* name = entity.TryGet<NameComponent>();
            return name ? name->Name : "an unnamed entity";
        }

        // "Lid in First": the name with that of the nearest instance above the entity, if it is in one
        std::string NameInInstance(ConstEntity entity)
        {
            for (entt::entity above = entity.Get<RelationshipComponent>().Parent; above != entt::null;
                above = entity.GetEntities()->Get<RelationshipComponent>(above).Parent)
            {
                if (const ConstEntity instance = entity.GetEntities()->GetEntity(above); instance.Has<SceneInstanceComponent>())
                    return NameOf(entity) + " in " + NameOf(instance);
            }

            return NameOf(entity);
        }

        // Only ids written by hand can meet, as the editor makes random ones
        void WarnIfTaken(EntityID id, ConstEntity source, ConstEntity instance)
        {
            const ConstEntity taken = id ? instance.GetEntities()->FindEntity(id) : ConstEntity{};

            // Before the names are put together, as this runs for every entity of an instance, in a game too
            if (id && !taken)
                return;

            const std::string name = NameOf(source) + " in " + NameOf(instance);

            if (!id)
                LOG_WARN("[Scene] {} gets an empty id, so no reference can name it. Give it another id in its file, or take its id out to get a new one", name);
            else
                LOG_WARN("[Scene] {} and {} have the same id, so a reference to it only finds the first. Give one of them another id in its file, or take its id out to get a new one",
                    NameInInstance(taken), name);
        }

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
                const EntityRetarget follow = IntoInstance(root, instance);
                std::vector<Entity> copies;

                CopySceneComponents(root, instance, Assets.Types());

                for (const entt::entity child : root.Get<RelationshipComponent>().Children)
                    CopyInstanced(root.GetEntities()->GetEntity(child), instance, instance, follow, copies);

                // Once all of them are there, as they can refer to a later one, and to one in a nested instance
                RetargetSceneComponents(instance, Assets.Types(), follow);
                RetargetOwnComponents(copies, Assets.Types(), follow);
            }

            // Makes the source's copy, with what is under it, for the instance, and adds each to the copies. Not what is in a
            // nested instance, which is of another scene, and has its references followed with that one's ids.
            void CopyInstanced(ConstEntity source, Entity parent, ConstEntity instance, const EntityRetarget& follow, std::vector<Entity>& copies)
            {
                const EntityID id = follow(source.Get<IdComponent>().Id);
                WarnIfTaken(id, source, instance);

                const Entity copy = CopyEntityAlone(source, id, *parent.GetEntities(), parent, Assets.Types());
                SceneInternal::Registry(*parent.GetEntities()).emplace<InstancedComponent>(copy.GetRaw());

                copies.push_back(copy);

                if (const auto* nested = copy.TryGet<SceneInstanceComponent>())
                {
                    Expand(copy, nested->Scene);
                    return;
                }

                for (const entt::entity child : source.Get<RelationshipComponent>().Children)
                    CopyInstanced(source.GetEntities()->GetEntity(child), copy, instance, follow, copies);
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

        // Takes away what is under the entity, and its components besides the inline ones
        void RemoveContent(Entity entity, const TypeRegistry& types)
        {
            SceneEntities& entities = *entity.GetEntities();

            // Each child removes itself from this list, so it needs a copy
            const std::vector<entt::entity> children = entity.Get<RelationshipComponent>().Children;
            for (const entt::entity child : children)
                entities.Destroy(entities.GetEntity(child));

            for (const TypeInfo& type : Components(types))
            {
                if (!type.InlineInFile)
                    entity.Remove(type);
            }

            SceneInternal::Registry(entities).remove<UnknownComponents>(entity.GetRaw());
        }

        void RemoveInstancedMarks(Entity under)
        {
            for (const entt::entity handle : under.Get<RelationshipComponent>().Children)
            {
                const Entity child = under.GetEntities()->GetEntity(handle);
                SceneInternal::Registry(*under.GetEntities()).remove<InstancedComponent>(handle);

                // What is in a nested instance stays its scene's
                if (!child.Has<SceneInstanceComponent>())
                    RemoveInstancedMarks(child);
            }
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

    EntityID InstancedEntityId(EntityID instance, EntityID root, EntityID source)
    {
        for (size_t i = 0; i < source.Uuid.Bytes.size(); ++i)
            source.Uuid.Bytes[i] ^= instance.Uuid.Bytes[i] ^ root.Uuid.Bytes[i];

        return source;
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
        MakeSceneInstance(entity, source, assets, owner);

        if (const SceneAsset* asset = assets.Find(source))
        {
            const ConstEntity root = asset->Entities.GetRoot();

            CopyInlineComponents(root, entity, assets.Types());
            entity.Patch<NameComponent>([&](NameComponent& component) { component.Name = name; });

            // They were written in its scene, and are of this one from now on
            RetargetOwnComponents({ &entity, 1 }, assets.Types(), IntoInstance(root, entity));
        }

        return entity;
    }

    void MakeSceneInstance(Entity entity, SceneID source, const AssetManager& assets, SceneID owner)
    {
        SceneInternal::Registry(*entity.GetEntities()).emplace<SceneInstanceComponent>(entity.GetRaw(), source);
        ExpandSceneInstances(entity, assets, owner); // which empties it first
    }

    void UnpackSceneInstance(Entity instance, const AssetManager& assets)
    {
        auto& registry = SceneInternal::Registry(*instance.GetEntities());
        const SceneAsset& source = assets.Get(instance.Get<SceneInstanceComponent>().Scene);

        if (const auto* placed = source.Entities.GetRoot().TryGet<SceneInstanceComponent>())
        {
            registry.replace<SceneInstanceComponent>(instance.GetRaw(), *placed);
            return;
        }

        registry.remove<SceneInstanceComponent>(instance.GetRaw());
        RemoveInstancedMarks(instance);
    }

    void ReplaceContent(Entity entity, ConstEntity with, const AssetManager& assets, SceneID owner)
    {
        RemoveContent(entity, assets.Types());
        SceneInternal::Registry(*entity.GetEntities()).remove<SceneInstanceComponent>(entity.GetRaw());

        CopyContent(with, entity, assets.Types());
        ExpandSceneInstances(entity, assets, owner);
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
        RemoveContent(instance, types);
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
