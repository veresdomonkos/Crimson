#include "crimson/scene/scene_file.hpp"

#include <algorithm>
#include <format>
#include <functional>
#include <stdexcept>
#include <vector>

#include "crimson/assets/value_json.hpp"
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

        // What Components lists, looked up once for a walk over many entities
        std::vector<std::reference_wrapper<const TypeInfo>> ListComponents(const TypeRegistry& types)
        {
            auto components = Components(types);
            return { components.begin(), components.end() };
        }

        // The fields of the component, from the object that has them: its own, or the node's for an inline type
        void ReadComponent(const TypeInfo& type, const Json& json, Entity entity, const ReadPlace& at)
        {
            const ComponentInfo& info = *ComponentOf(type);

            entity.Patch(type, [&](MutAnyPtr component)
            {
                ReadValue(json, component, at);

                if (info.Constrain)
                    info.Constrain(component);
            });
        }

        void AddUnknown(Entity entity, const std::string& type, const Json& value)
        {
            SceneInternal::Registry(*entity.GetEntities()).get_or_emplace<UnknownComponents>(entity.GetRaw()).Components.push_back({ type, value.dump() });
        }

        void ReadNode(const Json& j, SceneEntities& entities, ConstEntity parent, const ReadPlace& at)
        {
            const TypeRegistry& types = at.Assets.Types();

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
                    if (std::ranges::none_of(type.Fields, [&](const FieldInfo& field) { return j.contains(field.Key); }))
                        continue;

                    entity.Emplace(type);
                }

                ReadComponent(type, j, entity, at);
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

                if (!entity.Has(*type))
                    entity.Emplace(*type);

                ReadComponent(*type, value, entity, { at.Assets, at.File, key });
            }

            if (const auto instance = j.find("instance"); instance != j.end())
            {
                SceneID source;
                ReadValue(*instance, &source, { at.Assets, at.File, "instance" });

                if (source)
                    SceneInternal::Registry(entities).emplace<SceneInstanceComponent>(entity.GetRaw(), source);
            }

            if (const auto children = j.find("children"); children != j.end())
            {
                if (!children->is_array())
                    throw std::runtime_error("'children' isn't a list");

                for (const Json& child : *children)
                    ReadNode(child, entities, entity, at);
            }
        }

        Json WriteNode(const SceneEntities& entities, entt::entity handle, const AssetDatabase& assets)
        {
            const TypeRegistry& types = assets.Types();

            // An instance only has what can differ between instances, the rest comes from its scene
            const auto* instance = entities.TryGet<SceneInstanceComponent>(handle);

            Json j;

            j["id"] = entities.Get<IdComponent>(handle).Id.ToString();

            // In the order the types were registered
            for (const TypeInfo& type : Components(types))
            {
                if (!type.InlineInFile)
                    continue;

                if (const ConstAnyPtr component = entities.Find(handle, type))
                {
                    WriteFields(j, component, assets);

                    if (type.Flag)
                        j[type.Flag->Key] = type.Flag->WhenPresent;
                }
            }

            if (!instance)
            {
                for (const TypeInfo& type : Components(types))
                {
                    if (type.InlineInFile)
                        continue;

                    if (const ConstAnyPtr component = entities.Find(handle, type))
                        j[type.Id] = *WriteValue(component, assets);
                }

                if (const auto* unknown = entities.TryGet<UnknownComponents>(handle))
                {
                    for (const UnknownComponent& component : unknown->Components)
                        j[component.TypeId] = Json::parse(component.Json);
                }
            }
            else
            {
                j["instance"] = *WriteValue(&instance->Scene, assets);
            }

            const auto& children = entities.Get<RelationshipComponent>(handle).Children;

            if (!instance && !children.empty())
            {
                Json list = Json::array();

                for (const entt::entity child : children)
                {
                    if (!entities.Has<InstancedComponent>(child))
                        list.push_back(WriteNode(entities, child, assets));
                }

                j["children"] = std::move(list);
            }

            return j;
        }

        void VisitNode(Json& node, const TypeRegistry& types, const std::function<void(const TypeInfo&, Json&)>& visit)
        {
            if (!node.is_object())
                return;

            // The fields of an inline component are among the node's own
            for (const TypeInfo& type : Components(types))
            {
                if (type.InlineInFile)
                    visit(type, node);
            }

            for (auto& [key, component] : node.items())
            {
                if (const TypeInfo* type = types.IsNodeKey(key) ? nullptr : FindComponentType(types, key))
                    visit(*type, component);
            }

            if (const auto instance = node.find("instance"); instance != node.end())
                visit(TypeOf<SceneID>(), *instance);

            if (const auto children = node.find("children"); children != node.end())
                scene_entities::VisitJson(*children, types, visit);
        }

        // Gives the node and the ones under it that have no id one, first among their keys as WriteNode has it
        bool AddNodeIds(Json& node)
        {
            if (!node.is_object())
                return false;

            bool added = false;

            if (!node.contains("id"))
            {
                Json withId = Json::object();
                withId["id"] = EntityID::Generate().ToString();

                for (auto& [key, value] : node.items())
                    withId[key] = std::move(value);

                node = std::move(withId);
                added = true;
            }

            if (const auto children = node.find("children"); children != node.end())
                added = scene_entities::FillIds(*children) || added;

            return added;
        }
    }

    namespace scene_entities
    {
        void Read(const Json& json, SceneEntities& entities, const ReadPlace& at)
        {
            if (!json.is_array())
                throw std::runtime_error("'entities' isn't a list");

            entities.Clear();

            for (const Json& entity : json)
                ReadNode(entity, entities, Entity{}, at);
        }

        Json Write(const SceneEntities& entities, const AssetDatabase& assets)
        {
            Json list = Json::array();

            for (const entt::entity root : entities.GetRoots())
            {
                if (!entities.Has<InstancedComponent>(root))
                    list.push_back(WriteNode(entities, root, assets));
            }

            return list;
        }

        void VisitValues(const SceneEntities& entities, const TypeRegistry& types, const std::function<void(ConstAnyPtr)>& visit)
        {
            const auto components = ListComponents(types);

            for (const entt::entity handle : entities.View<IdComponent>(entt::exclude<InstancedComponent>))
            {
                for (const TypeInfo& type : components)
                {
                    if (const ConstAnyPtr component = entities.Find(handle, type))
                        visit(component);
                }

                if (const auto* instance = entities.TryGet<SceneInstanceComponent>(handle))
                    visit(&instance->Scene);
            }
        }

        void VisitJson(Json& json, const TypeRegistry& types, const std::function<void(const TypeInfo&, Json&)>& visit)
        {
            if (!json.is_array())
                return;

            for (Json& entity : json)
                VisitNode(entity, types, visit);
        }

        bool FillIds(Json& json)
        {
            if (!json.is_array())
                return false;

            bool added = false;

            for (Json& entity : json)
                added = AddNodeIds(entity) || added;

            return added;
        }

        void RetargetEntities(SceneEntities& entities, const TypeRegistry& types, const EntityRetarget& retarget)
        {
            // Collected first, as a write can't happen while the entities are walked
            const auto view = entities.View<IdComponent>(entt::exclude<InstancedComponent>);
            const std::vector<entt::entity> handles(view.begin(), view.end());

            const auto components = ListComponents(types);

            for (const entt::entity handle : handles)
            {
                for (const TypeInfo& type : components)
                {
                    bool refers = false;

                    ForEachSingle(entities.Find(handle, type), [&](ConstAnyPtr single)
                    {
                        const EntityID* id = single.TryAs<EntityID>();
                        refers = refers || (id && *id);
                    });

                    if (refers)
                        entities.Patch(handle, type, [&](MutAnyPtr component) { crimson::RetargetEntities(component, retarget); });
                }
            }
        }
    }
}
