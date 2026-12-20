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
#include "crimson/scene/entity_copy.hpp"
#include "crimson/scene/scene_file.hpp"
#include "crimson/scene/scene_instances.hpp"
#include "crimson/types/type_registry.hpp"

namespace crimson
{
    namespace
    {
        // Where a staged root goes: under the parent at the index, or right after another entity, which is looked at when it
        // is placed, as the entities before it may have moved it
        struct Slot
        {
            Entity Parent;
            size_t Index = 0;
            Entity After;
        };

        Entity ParentOf(Scene& scene, Entity entity)
        {
            const entt::entity parent = entity.Get<RelationshipComponent>().Parent;
            return parent == entt::null ? Entity{} : scene.GetEntity(parent);
        }

        // The entities without an ancestor among them, in the order they were given
        std::vector<Entity> CollectRoots(std::span<const Entity> entities)
        {
            std::vector<Entity> roots;

            for (const Entity entity : entities)
            {
                if (!entity || std::ranges::find(roots, entity) != roots.end())
                    continue;

                bool covered = false;

                for (entt::entity ancestor = entity.Get<RelationshipComponent>().Parent; ancestor != entt::null && !covered;
                    ancestor = entity.GetEntities()->Get<RelationshipComponent>(ancestor).Parent)
                {
                    covered = std::ranges::any_of(entities, [&](Entity other) { return other.GetRaw() == ancestor && other.GetEntities() == entity.GetEntities(); });
                }

                if (!covered)
                    roots.push_back(entity);
            }

            return roots;
        }

        void LoadAssetsUnder(AssetManager& assets, Entity entity)
        {
            LoadComponentAssets(assets, entity);

            const std::vector<entt::entity> children = entity.Get<RelationshipComponent>().Children;

            for (const entt::entity child : children)
                LoadAssetsUnder(assets, entity.GetEntities()->GetEntity(child));
        }

        // The staged entities made in the scene, each root at its slot, with new ids that the references between them
        // follow. Nothing if one of them has an instance of the owner.
        std::vector<Entity> Place(SceneEntities& staging, std::span<const Slot> slots, Scene& scene, AssetManager& assets, SceneID owner)
        {
            const TypeRegistry& types = assets.Types();
            const std::unordered_map<EntityID, EntityID> renamed = RenewEntityIds(staging);

            FieldTraits<SceneEntities>::RetargetEntities(staging, types, [&](EntityID id)
            {
                if (const auto found = renamed.find(id); found != renamed.end())
                    return found->second;

                return scene.FindEntity(id) ? id : EntityID{};
            });

            // The scenes of instances have to be there to look into them, and to copy what is in them
            FieldTraits<SceneEntities>::ForEachReference(staging, assets.Context(), [&assets](AssetID id) { assets.Load(id); });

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

            const std::vector<entt::entity> roots(staging.GetRoots().begin(), staging.GetRoots().end());
            assert(roots.size() == slots.size());

            std::vector<Entity> created;

            for (size_t index = 0; index < roots.size(); ++index)
            {
                const Slot& slot = slots[index];
                const Entity parent = slot.After ? ParentOf(scene, slot.After) : slot.Parent;
                const size_t position = slot.After ? scene.GetSiblingIndex(slot.After) + 1 : slot.Index;

                const Entity copy = CopyEntity(staging, roots[index], scene.Entities(), parent, types, true);
                scene.SetSiblingIndex(copy, position);
                created.push_back(copy);
            }

            // A copy of an instance root has no entities under it yet
            ExpandSceneInstances(scene, assets, owner);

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
        std::vector<Entity> Duplicate(Scene& scene, std::span<const Entity> entities, AssetManager& assets, SceneID owner)
        {
            // One set for all of them, so that a reference from one copied root to another follows
            SceneEntities staging;
            std::vector<Slot> slots;

            for (const Entity root : CollectRoots(entities))
            {
                CopyEntity(root, staging, Entity{}, assets.Types(), true);
                slots.push_back({ .After = root });
            }

            return Place(staging, slots, scene, assets, owner);
        }

        std::string Write(Scene& scene, std::span<const Entity> entities, const AssetManager& assets)
        {
            SceneEntities staging;

            for (const Entity root : CollectRoots(entities))
            {
                const Entity copy = CopyEntity(root, staging, Entity{}, assets.Types(), true);
                copy.Patch<TransformComponent>([&](TransformComponent& transform) { transform.SetFromMatrix(scene.ComputeWorldMatrix(root)); });
            }

            nlohmann::ordered_json file;
            file["crimson"] = "entities";
            const DocumentContext context = assets.Context();
            file["entities"] = FieldTraits<SceneEntities>::Write(staging, &context).value_or(nlohmann::ordered_json::array());

            return documents::Dump(file);
        }

        std::vector<Entity> Paste(std::string_view text, Scene& scene, Entity parent, size_t index, AssetManager& assets, SceneID owner)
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

                const DocumentContext context = assets.Context();
                FieldTraits<SceneEntities>::Read(*entities, staging, FieldReadContext{ &context, "the clipboard", "entities" });
            }
            catch (const std::exception& error)
            {
                LOG_ERROR("[Scene] Can't paste what the clipboard holds: {}", error.what());
                return {};
            }

            // Where each root was in the world, which is what it keeps under its new parent
            std::vector<glm::mat4> worlds;
            std::vector<Slot> slots;

            for (const entt::entity root : staging.GetRoots())
            {
                worlds.push_back(staging.Get<TransformComponent>(root).GetLocalMatrix());
                slots.push_back({ .Parent = parent, .Index = index + slots.size() });
            }

            const std::vector<Entity> created = Place(staging, slots, scene, assets, owner);
            const glm::mat4 toLocal = glm::inverse(scene.ComputeWorldMatrix(parent));

            for (size_t root = 0; root < created.size(); ++root)
                created[root].Patch<TransformComponent>([&](TransformComponent& transform) { transform.SetFromMatrix(toLocal * worlds[root]); });
            return created;
        }
    }

    namespace component_values
    {
        std::string Write(const TypeInfo& type, Entity entity, const DocumentContext& context)
        {
            const ConstAnyPtr component = entity.Find(type);
            if (!component)
                return {};

            nlohmann::ordered_json file;
            file["crimson"] = "component";
            file["type"] = type.Id;
            file["values"] = documents::WriteFields(type.Fields, component, context);

            return documents::Dump(file);
        }

        const TypeInfo* TypeOfText(std::string_view text, const TypeRegistry& types)
        {
            nlohmann::ordered_json values;
            return ParseComponent(text, types, values);
        }

        bool Paste(std::string_view text, Entity entity, Scene& scene, AssetManager& assets)
        {
            nlohmann::ordered_json values;
            const TypeInfo* type = entity ? ParseComponent(text, assets.Types(), values) : nullptr;
            if (!type)
                return false;

            // Made with its defaults, so what the text leaves out (an entity that was cleared) is as a new one has it
            SceneEntities holder;
            const Entity staged = holder.Create("", EntityID{}, Entity{});
            const ComponentFacet& facet = *ComponentOf(*type);

            if (!staged.Has(*type))
                staged.Emplace(*type);

            const DocumentContext context = assets.Context();
            bool read = false;

            staged.Patch(*type, [&](MutAnyPtr component)
            {
                read = documents::ReadFields(type->Fields, values, component, context, "the clipboard");
                if (!read)
                    return;

                if (facet.Constrain)
                    facet.Constrain(component);

                // An entity that this scene doesn't have means nothing in it
                for (const FieldInfo& field : type->Fields)
                {
                    if (const EntityFieldFacet* retarget = field.Facets.Find<EntityFieldFacet>(); retarget && retarget->RetargetEntities)
                        retarget->RetargetEntities(component, assets.Types(), [&scene](EntityID id) { return scene.FindEntity(id) ? id : EntityID{}; });
                }
            });

            if (!read)
                return false;

            // The same values are no write, as for any edit
            const ConstAnyPtr current = entity.Find(*type);

            if (!current || !type->Value->Equal(current, staged.Find(*type)))
                entity.GetEntities()->CopyComponent(*type, holder, staged.GetRaw(), entity.GetRaw());

            LoadComponentAssets(assets, entity);
            return true;
        }
    }
}
