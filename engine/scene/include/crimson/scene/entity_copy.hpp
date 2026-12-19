#pragma once
#include <unordered_map>

#include "crimson/scene/entity.hpp"

namespace crimson
{
    class TypeRegistry;

    // Copies of entities between scenes' entities, component by component through the registry's types, with no data
    // made in between. A snapshot of an entity, one that is put back by undo, and what an instance has are such copies.

    // The entity and, with its children, what is under it, made as children of the parent in the other entities, which are
    // a root if it is invalid. It keeps its id and name, whether it is active and the components the registry doesn't know. An
    // instance keeps its scene but not what came from it, and neither does what is under it that came from an instance.
    Entity CopyEntity(Entity from, SceneEntities& to, Entity parent, const TypeRegistry& types, bool withChildren);

    // The same from entities that are only read, like a scene an instance is copied from, which this leaves as it was
    Entity CopyEntity(const SceneEntities& from, entt::entity source, SceneEntities& to, Entity parent, const TypeRegistry& types, bool withChildren);

    // Gives every entity that is not from an instance an id of its own, and returns the new id of each old one. This is the
    // only place ids are renamed, for a copy of entities and for a scene that is made from another.
    [[nodiscard]] std::unordered_map<EntityID, EntityID> RenewEntityIds(SceneEntities& entities);

    // Makes the second entity what the first is, apart from its id, its children and where it is: its name and components,
    // including removing those the first doesn't have
    void OverwriteEntity(Entity from, Entity to, const TypeRegistry& types);

    // Whether the entities are the same, by the registry's types' fields, its id, name and whether it is active, without
    // their children. What is worked out from them (the world transform) isn't a field, so it never counts.
    [[nodiscard]] bool SameEntity(Entity a, Entity b, const TypeRegistry& types);
}
