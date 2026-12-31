#pragma once
#include <functional>
#include <memory>

#include <entt/entity/registry.hpp>

#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/reflection/any_ptr.hpp"

namespace crimson
{
    // The base of the classes with code that are put on entities. An object of one is added, saved, copied and found like a
    // component, with these differences:
    // - It stays where it is in memory, so what works together in a running scene can have pointers to it.
    // - A copy is a new object that gets the exported fields only. What else it has is of the scene it runs in.
    //
    // The edited scene has the objects too, where nothing calls them, so a constructor only gives the fields their values.
    class EntityObject
    {
    public:
        EntityObject() = default;
        virtual ~EntityObject() = default;

        EntityObject(const EntityObject&) = delete;
        EntityObject& operator=(const EntityObject&) = delete;

        // The one it is on
        [[nodiscard]] Entity GetEntity() const { return m_entity; }
    private:
        friend class SceneEntities;

        Entity m_entity;
    };

    // What an entity has of one class. Each class has a pool of these.
    struct OwnedObject
    {
        std::unique_ptr<EntityObject> Owner;
        MutAnyPtr Object; // the same one, as its own class
        bool IsRemoving = false;
    };

    // What only such a class has as a component. A script's class is made with this too, with a Make that makes the engine's own
    // object for it.
    struct EntityObjectInfo final : ComponentInfo
    {
        std::function<OwnedObject()> Make;
        entt::id_type Pool = 0;

        // Fills in how a registry gets, finds and copies one, which follows from the two
        void Setup(entt::id_type pool, std::function<OwnedObject()> make);

        // Null if the entity doesn't have one
        [[nodiscard]] const OwnedObject* On(const entt::registry& registry, entt::entity entity) const;
    };

    // What the type has if its objects are EntityObjects, or null
    [[nodiscard]] inline const EntityObjectInfo* EntityObjectOf(const TypeInfo& type)
    {
        return dynamic_cast<const EntityObjectInfo*>(type.Role.get());
    }

    // Gives the one the values of the other's exported fields. Both are of the same type.
    void AssignExported(MutAnyPtr to, ConstAnyPtr from);
}
