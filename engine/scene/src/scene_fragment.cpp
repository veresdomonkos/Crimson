#include "crimson/scene/scene_fragment.hpp"

#include <algorithm>
#include <cassert>
#include <exception>
#include <optional>
#include <stdexcept>
#include <unordered_map>

#include "crimson/assets/asset_manager.hpp"
#include "crimson/core/log.hpp"
#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/component_types.hpp"
#include "crimson/scene/derived_components.hpp"
#include "crimson/scene/entity_copy.hpp"
#include "crimson/scene/scene_file.hpp"
#include "crimson/scene/scene_instances.hpp"
#include "crimson/reflection/type_registry.hpp"

namespace crimson
{
    namespace
    {
        // Where a staged entity goes: under the parent at the index, or right after another entity, which is looked at when it
        // is placed, as the entities before it may have moved it
        struct Slot
        {
            ConstEntity Parent;
            size_t Index = 0;
            ConstEntity After;
        };

        // The entities without an ancestor among them, in the order they were given
        std::vector<ConstEntity> CollectTopmost(std::span<const ConstEntity> entities)
        {
            std::vector<ConstEntity> topmost;

            for (const ConstEntity entity : entities)
            {
                if (!entity || std::ranges::find(topmost, entity) != topmost.end())
                    continue;

                bool covered = false;

                for (entt::entity ancestor = entity.Get<RelationshipComponent>().Parent; ancestor != entt::null && !covered;
                    ancestor = entity.GetEntities()->Get<RelationshipComponent>(ancestor).Parent)
                {
                    covered = std::ranges::any_of(entities, [&](ConstEntity other) { return other.GetRaw() == ancestor && other.GetEntities() == entity.GetEntities(); });
                }

                if (!covered)
                    topmost.push_back(entity);
            }

            return topmost;
        }

        void LoadAssetsUnder(AssetManager& assets, ConstEntity entity)
        {
            LoadComponentAssets(assets, entity);

            const std::vector<entt::entity> children = entity.Get<RelationshipComponent>().Children;

            for (const entt::entity child : children)
                LoadAssetsUnder(assets, entity.GetEntities()->GetEntity(child));
        }

        // Adds, for each entity under the copy of an instance, the id it had when the instance's was `before`, and the one it
        // has now. All of them move with the instance, also what is in a nested one.
        void AddIdsUnder(ConstEntity entity, EntityID before, EntityID now, std::unordered_map<EntityID, EntityID>& ids)
        {
            for (const entt::entity handle : entity.Get<RelationshipComponent>().Children)
            {
                const ConstEntity child = entity.GetEntities()->GetEntity(handle);
                const EntityID id = child.Get<IdComponent>().Id;

                ids.emplace(InstancedEntityId(before, now, id), id);
                AddIdsUnder(child, before, now, ids);
            }
        }

        // Points what the copies of the staged entities refer to at the copies, also at what is in the instances among them. What
        // the scene doesn't have is cleared.
        void FollowCopies(const std::unordered_map<EntityID, EntityID>& renewed, Scene& scene, const TypeRegistry& types)
        {
            std::unordered_map<EntityID, EntityID> ids = renewed;
            std::vector<Entity> copies;

            for (const auto& [before, id] : renewed)
            {
                const Entity copy = scene.FindEntity(id);

                // The staging's own root isn't copied
                if (!copy)
                    continue;

                copies.push_back(copy);

                if (copy.Has<SceneInstanceComponent>())
                    AddIdsUnder(copy, before, id, ids);
            }

            RetargetOwnComponents(copies, types, [&](EntityID id)
            {
                if (const auto found = ids.find(id); found != ids.end())
                    return found->second;

                return scene.FindEntity(id) ? id : EntityID{};
            });
        }

        // The staged entities made in the scene, each one under the staging's root at its slot, with new ids that the references
        // between them follow. Nothing if one of them has an instance of the owner.
        std::vector<Entity> Place(SceneEntities& staging, std::span<const Slot> slots, Scene& scene, AssetManager& assets, SceneID owner)
        {
            const TypeRegistry& types = assets.Types();
            const std::unordered_map<EntityID, EntityID> renewed = staging.RenewIds();

            // The scenes of instances have to be there to look into them, and to copy what is in them
            scene_entities::VisitValues(staging, types, [&assets](ConstAnyPtr value) { assets.LoadReferences(value); });

            if (owner)
            {
                for (const auto [handle, instance] : staging.View<SceneInstanceComponent>().each())
                {
                    if (instance.Scene && SceneUses(instance.Scene, owner, assets))
                    {
                        const AssetInfo* info = assets.Database().GetInfo(instance.Scene);
                        LOG_ERROR("[Scene] Can't put {} in here, as it would then contain itself", info ? info->Path : "that scene");
                        return {};
                    }
                }
            }

            const std::vector<entt::entity>& staged = staging.GetRoot().Get<RelationshipComponent>().Children;
            assert(staged.size() == slots.size());

            std::vector<Entity> created;

            for (size_t index = 0; index < staged.size(); ++index)
            {
                const Slot& slot = slots[index];
                const ConstEntity parent = slot.After ? scene.GetEntity(slot.After.Get<RelationshipComponent>().Parent) : slot.Parent;
                const size_t position = slot.After ? scene.GetSiblingIndex(slot.After) + 1 : slot.Index;

                const Entity copy = CopyEntity(staging.GetEntity(staged[index]), scene.Entities(), parent, types);
                scene.SetSiblingIndex(copy, position);
                created.push_back(copy);
            }

            for (const Entity entity : created)
                ExpandSceneInstances(entity, assets, owner);

            FollowCopies(renewed, scene, types);

            for (const Entity entity : created)
                LoadAssetsUnder(assets, entity);

            return created;
        }

        // The JSON of the text if it is an object made by Crimson for that kind of thing. The clipboard holds any text, so
        // anything else is nothing, quietly.
        std::optional<nlohmann::ordered_json> ParseKind(std::string_view text, std::string_view kind)
        {
            const size_t first = text.find_first_not_of(" \t\r\n");
            if (first == std::string_view::npos || text[first] != '{')
                return std::nullopt;

            nlohmann::ordered_json file = nlohmann::ordered_json::parse(text, nullptr, false);
            if (!file.is_object())
                return std::nullopt;

            const auto header = file.find("crimson");
            if (header == file.end() || !header->is_string() || header->get<std::string>() != kind)
                return std::nullopt;

            return file;
        }

        // The type of a component's values, and the values
        const TypeInfo* ParseComponent(std::string_view text, const TypeRegistry& types, nlohmann::ordered_json& values)
        {
            std::optional<nlohmann::ordered_json> file = ParseKind(text, "component");
            if (!file)
                return nullptr;

            const auto id = file->find("type");
            const auto found = file->find("values");

            if (id == file->end() || !id->is_string() || found == file->end() || !found->is_object())
                return nullptr;

            const TypeInfo* type = types.Find(id->get<std::string>());
            if (!type || !ComponentOf(*type))
                return nullptr;

            values = std::move(*found);
            return type;
        }
    }

    namespace scene_fragments
    {
        std::vector<Entity> Duplicate(Scene& scene, std::span<const ConstEntity> entities, AssetManager& assets, SceneID owner)
        {
            // One set for all of them, so that a reference from one that is copied to another follows
            SceneEntities staging;
            std::vector<Slot> slots;

            for (const ConstEntity entity : CollectTopmost(entities))
            {
                if (entity == scene.GetRoot())
                    return {};

                CopyEntity(entity, staging, staging.GetRoot(), assets.Types());
                slots.push_back({ .After = entity });
            }

            return Place(staging, slots, scene, assets, owner);
        }

        std::string Write(std::span<const ConstEntity> entities, const AssetManager& assets)
        {
            SceneEntities staging;

            for (const ConstEntity entity : CollectTopmost(entities))
            {
                const Entity copy = CopyEntity(entity, staging, staging.GetRoot(), assets.Types());
                const TransformComponent local = staging.ToLocal(copy, entity.Get<WorldTransformComponent>().Matrix);
                copy.Patch<TransformComponent>([&](TransformComponent& transform) { transform = local; });
            }

            nlohmann::ordered_json file;
            file["crimson"] = "entities";
            file["entities"] = scene_entities::WriteUnder(staging.GetRoot(), assets.Database());

            return documents::Dump(file);
        }

        std::vector<Entity> Paste(std::string_view text, Scene& scene, ConstEntity parent, size_t index, AssetManager& assets, SceneID owner)
        {
            const std::optional<nlohmann::ordered_json> file = ParseKind(text, "entities");
            if (!file)
                return {};

            SceneEntities staging;

            try
            {
                const auto entities = file->find("entities");
                if (entities == file->end())
                    throw std::runtime_error("it has no entities");

                scene_entities::ReadUnder(*entities, staging.GetRoot(), { assets.Database(), "the clipboard", "entities" });
            }
            catch (const std::exception& error)
            {
                LOG_ERROR("[Scene] Can't paste what the clipboard holds: {}", error.what());
                return {};
            }

            // Where each one was in the world, which is what it keeps under its new parent
            std::vector<glm::mat4> worlds;
            std::vector<Slot> slots;

            for (const entt::entity handle : staging.GetRoot().Get<RelationshipComponent>().Children)
            {
                worlds.push_back(staging.Get<WorldTransformComponent>(handle).Matrix);
                slots.push_back({ .Parent = parent, .Index = index + slots.size() });
            }

            const std::vector<Entity> created = Place(staging, slots, scene, assets, owner);

            for (size_t i = 0; i < created.size(); ++i)
            {
                const TransformComponent local = scene.ToLocal(created[i], worlds[i]);
                created[i].Patch<TransformComponent>([&](TransformComponent& transform) { transform = local; });
            }

            return created;
        }
    }

    namespace component_values
    {
        std::string Write(const TypeInfo& type, ConstEntity entity, const AssetDatabase& assets)
        {
            const ConstAnyPtr component = entity.Find(type);
            if (!component)
                return {};

            nlohmann::ordered_json file;
            file["crimson"] = "component";
            file["type"] = type.Id;
            file["values"] = *WriteValue(component, assets);

            return documents::Dump(file);
        }

        const TypeInfo* TypeOfText(std::string_view text, const TypeRegistry& types)
        {
            nlohmann::ordered_json values;
            return ParseComponent(text, types, values);
        }

        AnyValue Read(std::string_view text, const Scene& scene, const AssetManager& assets)
        {
            nlohmann::ordered_json values;
            const TypeInfo* type = ParseComponent(text, assets.Types(), values);
            if (!type)
                return {};

            // From its defaults, so what the text leaves out (an entity that was cleared) is as a new one has it
            AnyValue component = AnyValue::New(*type);
            bool read = false;

            component.Patch([&](MutAnyPtr target)
            {
                try
                {
                    ReadFields(values, target, { assets.Database(), "the clipboard", {} });
                }
                catch (const std::exception& error)
                {
                    LOG_ERROR("[Scene] Can't paste what the clipboard holds: {}", error.what());
                    return;
                }

                read = true;

                const ComponentInfo& info = *ComponentOf(*type);
                if (info.Constrain)
                    info.Constrain(target);

                // An entity that this scene doesn't have means nothing in it
                RetargetEntities(target, [&scene](EntityID id) { return scene.FindEntity(id) ? id : EntityID{}; });
            });

            return read ? std::move(component) : AnyValue();
        }
    }
}
