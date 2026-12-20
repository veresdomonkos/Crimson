#include "crimson/scene/scene_file.hpp"

#include <algorithm>
#include <format>
#include <stdexcept>

#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/component_types.hpp"
#include "crimson/scene/scene_asset.hpp"
#include "scene_internal.hpp"
#include "crimson/types/type_registry.hpp"

namespace crimson
{
    namespace
    {
        // A registered type whose fields aren't the node's own
        const TypeInfo* FindComponentType(const TypeRegistry& types, std::string_view id)
        {
            const TypeInfo* type = types.Find(id);
            return type && ComponentOf(*type) && !type->InlineInFile ? type : nullptr;
        }

        // From the object that has the type's fields: the component's, or the node's for an inline type. A value of the
        // wrong type throws, which fails the file.
        void ReadFieldsFrom(const TypeInfo& type, const nlohmann::ordered_json& j, Entity entity, const FieldReadContext& context)
        {
            const ComponentFacet& facet = *ComponentOf(type);

            entity.Patch(type, [&](MutAnyPtr component)
            {
                for (const FieldInfo& field : type.Fields)
                {
                    if (const nlohmann::ordered_json* value = documents::FindKey(j, field.Key))
                        field.Read(*value, component, FieldReadContext{ context.Document, context.File, field.Key });
                }

                if (facet.Constrain)
                    facet.Constrain(component);
            });
        }

        void AddUnknown(Entity entity, const std::string& type, const nlohmann::ordered_json& value)
        {
            SceneInternal::Registry(*entity.GetEntities()).get_or_emplace<UnknownComponents>(entity.GetRaw()).Components.push_back({ type, value.dump() });
        }

        void ReadNode(const nlohmann::ordered_json& j, SceneEntities& entities, Entity parent, const FieldReadContext& context)
        {
            const TypeRegistry& types = detail::DocumentOf(context.Document)->Types;

            const std::string name = j.value("name", std::string{});

            const auto idText = j.find("id");
            const EntityID id = idText != j.end() ? EntityID::FromString(idText->get<std::string>()) : EntityID{};
            if (!id)
                throw std::runtime_error(std::format("an entity ('{}') has no valid id", name));

            const Entity entity = entities.Create(id, parent);

            // The fields of the components that are part of the node, like the transform's, are the node's own keys
            for (const TypeInfo& type : Components(types))
            {
                if (!type.InlineInFile)
                    continue;

                // A tag that is kept as a flag is added when its key holds the value that means it is there
                if (type.Flag)
                {
                    const auto flag = j.find(type.Flag->Key);
                    if (flag == j.end())
                        continue;

                    if (!flag->is_boolean())
                        throw std::runtime_error(std::format("'{}' isn't true or false", type.Flag->Key));

                    if (flag->get<bool>() == type.Flag->WhenPresent && !entity.Has(type))
                        entity.Emplace(type);

                    continue;
                }

                // One that the entity wasn't made with, like the name, is added only when the node has one of its keys. That is
                // the twin of the write, which writes an inline component's keys only when the entity has it.
                if (!entity.Has(type))
                {
                    if (std::ranges::none_of(type.Fields, [&](const FieldInfo& field) { return documents::FindKey(j, field.Key) != nullptr; }))
                        continue;

                    entity.Emplace(type);
                }

                ReadFieldsFrom(type, j, entity, context);
            }

            // Everything else is a component, by its type's id
            for (const auto& [key, value] : j.items())
            {
                if (types.IsNodeKey(key))
                    continue;

                const TypeInfo* type = FindComponentType(types, key);
                if (!type)
                {
                    AddUnknown(entity, key, value);
                    continue;
                }

                if (!value.is_object())
                    throw std::runtime_error(std::format("'{}' isn't an object", key));

                if (!entity.Has(*type))
                    entity.Emplace(*type);

                ReadFieldsFrom(*type, value, entity, context);
            }

            if (const auto instance = j.find("instance"); instance != j.end())
            {
                SceneID source;

                if (FieldTraits<SceneID>::Read(*instance, source, FieldReadContext{ context.Document, context.File, "instance" }))
                    SceneInternal::Registry(entities).emplace<SceneInstanceComponent>(entity.GetRaw(), source);
            }

            if (const auto children = j.find("children"); children != j.end())
            {
                if (!children->is_array())
                    throw std::runtime_error("'children' isn't a list");

                for (const nlohmann::ordered_json& child : *children)
                    ReadNode(child, entities, entity, context);
            }
        }

        // Adds the object's fields to the node, each under its key, which for an inline type is the node's own
        void WriteFieldsTo(const TypeInfo& type, ConstAnyPtr component, const DocumentContext& context, nlohmann::ordered_json& j)
        {
            for (const FieldInfo& field : type.Fields)
            {
                if (std::optional<nlohmann::ordered_json> written = field.Write(component, &context))
                    documents::SetKey(j, field.Key, std::move(*written));
            }
        }

        nlohmann::ordered_json WriteNode(const SceneEntities& entities, entt::entity handle, const DocumentContext& context)
        {
            // An instance only has what can differ between instances, the rest comes from its scene
            const auto* instance = entities.TryGet<SceneInstanceComponent>(handle);

            nlohmann::ordered_json j;

            j["id"] = entities.Get<IdComponent>(handle).Id.ToString();

            // In the order the types were registered
            for (const TypeInfo& type : Components(context.Types))
            {
                if (!type.InlineInFile)
                    continue;

                if (const ConstAnyPtr component = entities.Find(handle, type))
                {
                    WriteFieldsTo(type, component, context, j);

                    if (type.Flag)
                        j[type.Flag->Key] = type.Flag->WhenPresent;
                }
            }

            if (!instance)
            {
                for (const TypeInfo& type : Components(context.Types))
                {
                    if (type.InlineInFile)
                        continue;

                    if (const ConstAnyPtr component = entities.Find(handle, type))
                    {
                        nlohmann::ordered_json object = nlohmann::ordered_json::object();
                        WriteFieldsTo(type, component, context, object);
                        j[type.Id] = std::move(object);
                    }
                }

                if (const auto* unknown = entities.TryGet<UnknownComponents>(handle))
                {
                    for (const UnknownComponent& component : unknown->Components)
                        j[component.TypeId] = nlohmann::ordered_json::parse(component.Json);
                }
            }
            else
            {
                j["instance"] = asset_references::Write(context.Assets, instance->Scene);
            }

            const auto& children = entities.Get<RelationshipComponent>(handle).Children;

            if (!instance && !children.empty())
            {
                nlohmann::ordered_json list = nlohmann::ordered_json::array();

                for (const entt::entity child : children)
                {
                    if (!entities.Has<InstancedComponent>(child))
                        list.push_back(WriteNode(entities, child, context));
                }

                j["children"] = std::move(list);
            }

            return j;
        }

        bool WalkNodeReferences(nlohmann::ordered_json& node, const DocumentContext& context, const RefVisitor& visit)
        {
            if (!node.is_object())
                return false;

            bool visited = false;

            // The asset fields of the components that are registered. Those of the others can't be told from other values.
            for (const TypeInfo& type : Components(context.Types))
            {
                if (type.InlineInFile)
                    visited = documents::WalkReferences(node, type.Fields, context, visit) || visited;
            }

            for (auto& [key, component] : node.items())
            {
                const TypeInfo* type = context.Types.IsNodeKey(key) ? nullptr : FindComponentType(context.Types, key);
                if (type && component.is_object())
                    visited = documents::WalkReferences(component, type->Fields, context, visit) || visited;
            }

            if (const auto instance = node.find("instance"); instance != node.end())
                visited = visit(*instance, TypeOf<SceneAsset>(), std::string_view()) || visited;

            if (const auto children = node.find("children"); children != node.end())
                visited = FieldTraits<SceneEntities>::WalkReferences(*children, context, visit, std::string_view()) || visited;

            return visited;
        }

        // Gives the node and the ones under it that have no id one, first among their keys as WriteNode has it
        bool AddNodeIds(nlohmann::ordered_json& node)
        {
            if (!node.is_object())
                return false;

            bool added = false;

            if (!node.contains("id"))
            {
                nlohmann::ordered_json withId = nlohmann::ordered_json::object();
                withId["id"] = EntityID::Generate().ToString();

                for (auto& [key, value] : node.items())
                    withId[key] = std::move(value);

                node = std::move(withId);
                added = true;
            }

            if (const auto children = node.find("children"); children != node.end())
                added = FieldTraits<SceneEntities>::FillIds(*children) || added;

            return added;
        }
    }

    bool FieldTraits<SceneEntities>::Read(const nlohmann::ordered_json& j, SceneEntities& entities, const FieldReadContext& context)
    {
        if (!detail::DocumentOf(context.Document))
            return false;

        if (!j.is_array())
            throw std::runtime_error("'entities' isn't a list");

        entities.Clear();

        for (const nlohmann::ordered_json& entity : j)
            ReadNode(entity, entities, Entity{}, context);

        return true;
    }

    std::optional<nlohmann::ordered_json> FieldTraits<SceneEntities>::Write(const SceneEntities& entities, ConstAnyPtr document)
    {
        const DocumentContext* context = detail::DocumentOf(document);
        if (!context)
            return std::nullopt;

        nlohmann::ordered_json list = nlohmann::ordered_json::array();

        for (const entt::entity root : entities.GetRoots())
        {
            if (!entities.Has<InstancedComponent>(root))
                list.push_back(WriteNode(entities, root, *context));
        }

        return list;
    }

    bool FieldTraits<SceneEntities>::WalkReferences(nlohmann::ordered_json& j, const DocumentContext& context, const RefVisitor& visit, std::string_view)
    {
        if (!j.is_array())
            return false;

        bool visited = false;

        for (nlohmann::ordered_json& entity : j)
            visited = WalkNodeReferences(entity, context, visit) || visited;

        return visited;
    }

    bool FieldTraits<SceneEntities>::FillIds(nlohmann::ordered_json& j)
    {
        if (!j.is_array())
            return false;

        bool added = false;

        for (nlohmann::ordered_json& entity : j)
            added = AddNodeIds(entity) || added;

        return added;
    }

    void FieldTraits<SceneEntities>::ForEachReference(const SceneEntities& entities, const DocumentContext& context, const std::function<void(AssetID)>& visit)
    {
        for (const entt::entity handle : entities.View<IdComponent>(entt::exclude<InstancedComponent>))
        {
            for (const TypeInfo& type : Components(context.Types))
            {
                if (const ConstAnyPtr component = entities.Find(handle, type))
                {
                    for (const FieldInfo& field : type.Fields)
                    {
                        if (const AssetFieldFacet* facet = field.Facets.Find<AssetFieldFacet>(); facet && facet->ForEachReference)
                            facet->ForEachReference(component, &context, visit);
                    }
                }
            }

            if (const auto* instance = entities.TryGet<SceneInstanceComponent>(handle); instance && instance->Scene)
                visit(instance->Scene);
        }
    }

    bool FieldTraits<SceneEntities>::RetargetEntities(SceneEntities& entities, const TypeRegistry& types, const EntityRetarget& retarget)
    {
        // The types that have a field that refers to an entity, which are the only ones that can change
        std::vector<const TypeInfo*> referring;

        for (const TypeInfo& type : Components(types))
        {
            const auto refers = [](const FieldInfo& field)
            {
                const EntityFieldFacet* facet = field.Facets.Find<EntityFieldFacet>();
                return facet && facet->RetargetEntities;
            };

            if (std::ranges::any_of(type.Fields, refers))
                referring.push_back(&type);
        }

        // Collected first, as a write can't happen while the entities are walked
        const auto view = entities.View<IdComponent>(entt::exclude<InstancedComponent>);
        const std::vector<entt::entity> handles(view.begin(), view.end());

        bool changed = false;

        for (const entt::entity handle : handles)
        {
            const Entity entity = entities.GetEntity(handle);

            for (const TypeInfo* type : referring)
            {
                if (!entity.Has(*type))
                    continue;

                changed = PatchIfChanged(entity, *type, [&](MutAnyPtr component)
                {
                    for (const FieldInfo& field : type->Fields)
                    {
                        if (const EntityFieldFacet* facet = field.Facets.Find<EntityFieldFacet>(); facet && facet->RetargetEntities)
                            facet->RetargetEntities(component, types, retarget);
                    }
                }) || changed;
            }
        }

        return changed;
    }
}
