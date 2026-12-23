#include "crimson/scene/scene_file.hpp"

#include <algorithm>
#include <format>
#include <functional>
#include <stdexcept>
#include <unordered_set>
#include <vector>

#include "crimson/assets/value_json.hpp"
#include "crimson/core/log.hpp"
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

        // How messages name the entity of a node
        std::string NameOf(const Json& j)
        {
            return j.value("name", std::string{});
        }

        // An instance has the rest from its scene, so what a file written by hand says of it is left out
        void WarnNotOwn(const Json& j, const TypeRegistry& types, const ReadPlace& at)
        {
            for (const auto& [key, value] : j.items())
            {
                const bool isEmptyList = key == "children" && value.is_array() && value.empty();

                if ((key == "children" && !isEmptyList) || !types.IsNodeKey(key))
                    LOG_WARN("[Scene] '{}': '{}' of the instance '{}' is left out, as it comes from its scene", at.File, key, NameOf(j));
            }
        }

        EntityID ReadId(const Json& j)
        {
            const auto text = j.find("id");
            const EntityID id = text != j.end() ? EntityID::FromString(text->get<std::string>()) : EntityID{};
            if (!id)
                throw std::runtime_error(std::format("an entity ('{}') has no valid id", NameOf(j)));

            return id;
        }

        // Gives the entity, which was made with the node's id, what else the node has
        void ReadNode(const Json& j, Entity entity, const ReadPlace& at)
        {
            const TypeRegistry& types = at.Assets.Types();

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

            if (const auto instance = j.find("instance"); instance != j.end())
            {
                SceneID source;
                ReadValue(*instance, &source, { at.Assets, at.File, "instance" });

                if (source)
                {
                    SceneInternal::Registry(*entity.GetEntities()).emplace<SceneInstanceComponent>(entity.GetRaw(), source);
                    WarnNotOwn(j, types, at);
                    return;
                }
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

            if (const auto children = j.find("children"); children != j.end())
                scene_entities::ReadUnder(*children, entity, { at.Assets, at.File, "children" });
        }

        Json WriteNode(ConstEntity entity, const AssetDatabase& assets)
        {
            const TypeRegistry& types = assets.Types();

            Json j;

            j["id"] = entity.Get<IdComponent>().Id.ToString();

            // In the order the types were registered
            for (const TypeInfo& type : Components(types))
            {
                if (!type.InlineInFile)
                    continue;

                if (const ConstAnyPtr component = entity.Find(type))
                {
                    WriteFields(j, component, assets);

                    if (type.Flag)
                        j[type.Flag->Key] = type.Flag->WhenPresent;
                }
            }

            // An instance only has what can differ between instances, the rest comes from its scene
            if (const auto* instance = entity.TryGet<SceneInstanceComponent>())
            {
                j["instance"] = *WriteValue(&instance->Scene, assets);
                return j;
            }

            for (const TypeInfo& type : Components(types))
            {
                if (type.InlineInFile)
                    continue;

                if (const ConstAnyPtr component = entity.Find(type))
                    j[type.Id] = *WriteValue(component, assets);
            }

            if (const auto* unknown = entity.TryGet<UnknownComponents>())
            {
                for (const UnknownComponent& component : unknown->Components)
                    j[component.TypeId] = Json::parse(component.Json);
            }

            if (!entity.Get<RelationshipComponent>().Children.empty())
                j["children"] = scene_entities::WriteUnder(entity, assets);

            return j;
        }

        // Empty for one that is missing or isn't an id
        EntityID IdOf(const Json& node)
        {
            const auto id = node.find("id");
            if (id == node.end() || !id->is_string())
                return {};

            try
            {
                return EntityID::FromString(id->get<std::string>());
            }
            catch (const std::invalid_argument&)
            {
                return {};
            }
        }

        // Gives the node and the ones under it an id where they have none, and another one where an entity before them (seen) has
        // theirs. It goes first among their keys, as WriteNode has it.
        bool FillNodeIds(Json& node, std::unordered_set<EntityID>& seen)
        {
            if (!node.is_object())
                return false;

            bool changed = false;

            if (!node.contains("id"))
            {
                Json withId = Json::object();
                withId["id"] = EntityID::Generate().ToString();

                for (auto& [key, value] : node.items())
                    withId[key] = std::move(value);

                node = std::move(withId);
                changed = true;
            }
            else if (const EntityID id = IdOf(node); id && !seen.insert(id).second)
            {
                LOG_WARN("[Scene] Two entities have the id {}, so the second one gets another", id.ToString());
                node["id"] = EntityID::Generate().ToString();
                changed = true;
            }

            if (const auto children = node.find("children"); children != node.end() && children->is_array())
            {
                for (Json& child : *children)
                    changed = FillNodeIds(child, seen) || changed;
            }

            return changed;
        }
    }

    namespace scene_entities
    {
        void Read(const Json& root, SceneEntities& entities, const ReadPlace& at)
        {
            if (!root.is_object())
                throw std::runtime_error(std::format("'{}' isn't an object", at.Key));

            entities.Clear(ReadId(root));
            ReadNode(root, entities.GetRoot(), at);
        }

        void ReadUnder(const Json& list, Entity parent, const ReadPlace& at)
        {
            if (!list.is_array())
                throw std::runtime_error(std::format("'{}' isn't a list", at.Key));

            for (const Json& node : list)
                ReadNode(node, parent.GetEntities()->Create(ReadId(node), parent), at);
        }

        Json Write(const SceneEntities& entities, const AssetDatabase& assets)
        {
            return WriteNode(entities.GetRoot(), assets);
        }

        Json WriteUnder(ConstEntity parent, const AssetDatabase& assets)
        {
            Json list = Json::array();

            for (const entt::entity handle : parent.Get<RelationshipComponent>().Children)
            {
                const ConstEntity child = parent.GetEntities()->GetEntity(handle);

                if (!child.Has<InstancedComponent>())
                    list.push_back(WriteNode(child, assets));
            }

            return list;
        }

        void VisitValues(const SceneEntities& entities, const TypeRegistry& types, const std::function<void(ConstAnyPtr)>& visit)
        {
            const auto components = ListComponents(types);

            for (const entt::entity handle : entities.View<IdComponent>(entt::exclude<InstancedComponent>))
            {
                const ConstEntity entity = entities.GetEntity(handle);

                for (const TypeInfo& type : components)
                {
                    const ConstAnyPtr component = entity.Find(type);

                    if (component && IsOwn(entity, type))
                        visit(component);
                }

                if (const auto* instance = entity.TryGet<SceneInstanceComponent>())
                    visit(&instance->Scene);
            }
        }

        void VisitJson(Json& node, const TypeRegistry& types, const std::function<void(const TypeInfo&, Json&)>& visit)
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

            if (const auto children = node.find("children"); children != node.end() && children->is_array())
            {
                for (Json& child : *children)
                    VisitJson(child, types, visit);
            }
        }

        bool FillIds(Json& root)
        {
            std::unordered_set<EntityID> seen;
            return FillNodeIds(root, seen);
        }
    }
}
