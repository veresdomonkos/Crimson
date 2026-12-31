#pragma once
#include <span>

#include "crimson/scene/entity.hpp"
#include "crimson/scene/entity_fields.hpp"
#include "crimson/reflection/type_registry.hpp"

namespace crimson
{
    // Copies of entities between scenes' entities, component by component through the registry's types, with no data
    // made in between. A snapshot of an entity, one that is put back by undo, and what an instance has are such copies.

    // The entity and what is under it, made under the parent in the other entities. They keep their ids, names, whether they
    // are active and the components the registry doesn't know. An instance keeps its scene but not what came from it, which is
    // its other components (IsOwn) and what is under it, and neither does what is under an entity that came from one.
    Entity CopyEntity(ConstEntity from, SceneEntities& to, ConstEntity parent, const TypeRegistry& types);

    // The same with the entity as the root of the other entities, in place of all they had
    void CopyAsRoot(ConstEntity from, SceneEntities& to, const TypeRegistry& types);

    // What the other entity has besides its inline values, added to the entity: the scene of an instance, or else the
    // other components, and copies of what is under it. The entity has neither yet.
    void CopyContent(ConstEntity from, Entity to, const TypeRegistry& types);

    // Only the entity itself, with the id it is given
    Entity CopyEntityAlone(ConstEntity from, EntityID id, SceneEntities& to, ConstEntity parent, const TypeRegistry& types);

    // The components that are among an entity's own keys in a file, which an instance has itself: the name, transform and
    // active flag
    void CopyInlineComponents(ConstEntity from, Entity to, const TypeRegistry& types);

    // All the others, which an instance has from the root of its scene, also those the registry doesn't know
    void CopySceneComponents(ConstEntity from, Entity to, const TypeRegistry& types);

    // Points the entity ids that the components of the entities hold at other entities, as a copy needs for those that name
    // each other. The ids in a component are those of the file it is written in, so what an instance has from its scene
    // (IsFromItsScene) isn't touched. The components that aren't registered are left alone, as their ids can't be told from
    // other values.
    void RetargetOwnComponents(std::span<const Entity> entities, const TypeRegistry& types, const EntityRetarget& retarget);

    // The same for the rest, which is what the instance has from its scene
    void RetargetSceneComponents(Entity instance, const TypeRegistry& types, const EntityRetarget& retarget);
}
