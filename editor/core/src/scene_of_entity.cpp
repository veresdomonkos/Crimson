#include "crimson/editor/scene_of_entity.hpp"

#include <crimson/scene/component_types.hpp>
#include <crimson/scene/entity_copy.hpp>
#include <crimson/types/type_info.hpp>

namespace crimson::editor
{
    // Whether the id is of an entity of the scene that is neither the entity nor under it. One that names nothing isn't.
    static bool IsOutside(const Scene& scene, ConstEntity entity, EntityID id)
    {
        ConstEntity named = scene.FindEntity(id);
        if (!named)
            return false;

        // What is in a nested instance is under it too
        while (named && named != entity)
            named = scene.GetEntity(named.Get<RelationshipComponent>().Parent);

        return !named;
    }

    static void CollectOutside(const Scene& scene, ConstEntity entity, ConstEntity copy, const TypeRegistry& types, std::vector<OutsideReference>& found)
    {
        for (const TypeInfo& type : Components(types))
        {
            const ConstAnyPtr component = IsOwn(copy, type) ? copy.Find(type) : ConstAnyPtr();
            if (!component)
                continue;

            for (const FieldInfo& field : type.Fields)
            {
                ForEachSingle(field.In(component), [&](ConstAnyPtr single)
                {
                    const TypeInfo& value = *single.Type();
                    if (value.Kind != ValueKind::Entity)
                        return;

                    if (const EntityID id = value.EntityId.Get(single); id && IsOutside(scene, entity, id))
                        found.push_back({ copy.Get<IdComponent>().Id, type.Name, field.Hints.Label, id });
                });
            }
        }
    }

    EntityScene SceneOfEntity(const Scene& scene, ConstEntity entity, const TypeRegistry& types)
    {
        EntityScene made;
        SceneEntities& content = made.Content.Entities;
        CopyAsRoot(entity, content, types);

        std::vector<Entity> copies;
        for (const auto [handle, identity] : content.View<IdComponent>().each())
            copies.push_back(content.GetEntity(handle));

        // Before they are emptied
        for (const Entity copy : copies)
            CollectOutside(scene, entity, copy, types, made.LeftOut);

        RetargetOwnComponents(copies, types, [&](EntityID id) { return IsOutside(scene, entity, id) ? EntityID{} : id; });

        const Entity root = content.GetRoot();
        root.Patch<TransformComponent>([](TransformComponent& transform) { transform.Position = glm::vec3(0.0f); });
        root.Remove<NameComponent>();

        return made;
    }
}
