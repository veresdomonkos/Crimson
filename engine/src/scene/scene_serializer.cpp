#include "crimson/scene/scene_serializer.hpp"

#include <algorithm>
#include <filesystem>
#include <vector>

#include "crimson/asset_manager/asset_loader.hpp"
#include "crimson/scene/component_registry.hpp"
#include "crimson/core/log.hpp"

namespace crimson
{
    namespace
    {
        void ApplyComponents(Entity entity, const std::vector<SceneComponent>& components, const ComponentRegistry& registry)
        {
            for (const SceneComponent& component : components)
            {
                const ComponentType* type = registry.Find(component.Type);

                // Kept as it was read, to be saved again
                if (!type || !component.Raw.empty())
                {
                    entity.GetScene()->GetRegistry().get_or_emplace<UnknownComponents>(entity.GetHandle()).Components.push_back(component);
                    continue;
                }

                WriteComponent(*type, entity, component.Values);
            }
        }

        // Instantiating one scene, with the chain of scenes it is inside of
        struct Instantiation
        {
            Scene& Target;
            const ComponentRegistry& Components;
            const AssetLoader& Loader;
            std::vector<SceneID> Chain;

            void CreateNode(const SceneNode& node, Entity parent, bool readOnly)
            {
                const Entity entity = Target.CreateEntity(node.Name, parent);

                auto& name = entity.GetComponent<NameComponent>();
                name.Id = node.Id;
                name.Active = node.Active;

                if (readOnly)
                    Target.GetRegistry().emplace<InstancedComponent>(entity.GetHandle()); // empty, so AddComponent has no reference to give

                ApplyComponents(entity, node.Components, Components);

                if (node.Instance)
                    Expand(entity, node.Instance);

                for (const SceneNode& child : node.Children)
                    CreateNode(child, entity, readOnly);
            }

            void Expand(Entity instance, SceneID source)
            {
                instance.AddComponent<SceneInstanceComponent>(source);

                if (std::ranges::find(Chain, source) != Chain.end())
                {
                    const AssetInfo* info = Loader.Database().GetInfo(source);
                    LOG_ERROR("[Scene] {} contains itself, so that instance stays empty", info ? info->Path : "A scene");
                    return;
                }

                const std::optional<SceneData> data = Loader.Read(source);
                if (!data)
                    return;

                Chain.push_back(source);

                for (const SceneNode& root : data->Roots)
                    CreateNode(root, instance, true);

                Chain.pop_back();
            }
        };

        void CollectInstances(const std::vector<SceneNode>& nodes, std::vector<SceneID>& instances)
        {
            for (const SceneNode& node : nodes)
            {
                if (node.Instance)
                    instances.push_back(node.Instance);

                CollectInstances(node.Children, instances);
            }
        }
    }

    SceneNode CaptureNode(Entity entity, Scene& scene, const ComponentRegistry& components, bool withChildren)
    {
        const auto& name = entity.GetComponent<NameComponent>();

        SceneNode node;
        node.Id = name.Id;
        node.Name = name.Name;
        node.Active = name.Active;

        // An instance only has what can differ between instances, the rest comes from its scene
        const auto* instance = entity.TryGetComponent<SceneInstanceComponent>();

        for (const ComponentType& type : components.Types())
        {
            if (type.Has(entity) && (!instance || type.InlineInFile))
                node.Components.push_back(CaptureComponent(type, entity));
        }

        if (instance)
        {
            node.Instance = instance->Scene;
            return node;
        }

        if (const auto* unknown = entity.TryGetComponent<UnknownComponents>())
            node.Components.insert(node.Components.end(), unknown->Components.begin(), unknown->Components.end());

        if (withChildren)
        {
            for (const entt::entity child : entity.GetComponent<RelationshipComponent>().Children)
                node.Children.push_back(CaptureNode(scene.GetEntity(child), scene, components, true));
        }

        return node;
    }

    SceneData CaptureScene(Scene& scene, const SceneSettings& settings, const ComponentRegistry& components)
    {
        SceneData data;
        data.Settings = settings;

        for (const entt::entity root : scene.GetRoots())
            data.Roots.push_back(CaptureNode(scene.GetEntity(root), scene, components, true));

        return data;
    }

    void ApplyNode(Entity entity, const SceneNode& node, const ComponentRegistry& components)
    {
        auto& name = entity.GetComponent<NameComponent>();
        name.Name = node.Name;
        name.Active = node.Active;

        for (const ComponentType& type : components.Types())
        {
            if (!type.InlineInFile && type.Has(entity) && !node.FindComponent(type.Id))
                type.Remove(entity);
        }

        entity.RemoveComponent<UnknownComponents>();
        ApplyComponents(entity, node.Components, components);
    }

    Entity FindEntity(Scene& scene, AssetID id)
    {
        for (const auto [handle, name] : scene.GetRegistry().view<NameComponent>(entt::exclude<InstancedComponent>).each())
        {
            if (name.Id == id)
                return scene.GetEntity(handle);
        }

        return {};
    }

    void InstantiateScene(const SceneData& data, Scene& scene, Entity parent, const ComponentRegistry& components, const AssetLoader& loader, SceneID owner)
    {
        Instantiation instantiation{ scene, components, loader, {} };

        if (owner)
            instantiation.Chain.push_back(owner);

        for (const SceneNode& root : data.Roots)
            instantiation.CreateNode(root, parent, false);
    }

    Entity CreateSceneInstance(SceneID source, Scene& scene, Entity parent, const ComponentRegistry& components, const AssetLoader& loader, SceneID owner)
    {
        const AssetInfo* info = loader.Database().GetInfo(source);
        if (!info || !info->Type.Is<SceneAsset>())
            return {};

        if (owner && SceneUses(source, owner, loader))
        {
            LOG_ERROR("[Scene] Can't put {} in here, as it would then contain itself", info->Path);
            return {};
        }

        const Entity entity = scene.CreateEntity(std::filesystem::path(info->Path).stem().string(), parent);

        Instantiation instantiation{ scene, components, loader, {} };

        if (owner)
            instantiation.Chain.push_back(owner);

        instantiation.Expand(entity, source);
        return entity;
    }

    bool SceneUses(SceneID scene, SceneID used, const AssetLoader& loader)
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

            if (const std::optional<SceneData> data = loader.Read(current))
                CollectInstances(data->Roots, pending);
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
