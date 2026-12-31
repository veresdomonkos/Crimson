#pragma once
#include <concepts>
#include <type_traits>

#include "crimson/scene/component_builder.hpp"
#include "crimson/reflection/entity_id.hpp"
#include "crimson/reflection/type_builder.hpp"

namespace crimson
{
    class CodeComponent;

    // A class with code whose objects are on entities, like a behaviour (code_component.hpp)
    template <typename T>
    concept CodeComponentType = std::derived_from<T, CodeComponent> && Described<T>;

    // The component T of an entity, like the Health that a health bar shows. It is the entity's id, and a file has only that, as
    // whoever has the reference knows the component. FindEntity gives the entity while it has the component. Keep this and not
    // a pointer, as components move in memory.
    template <typename T>
    class ComponentID
    {
    public:
        ComponentID() = default;

        // Of any entity, as a component can be added later or be gone for a while
        explicit ComponentID(EntityID entity) : m_entity(entity) {}

        operator EntityID() const { return m_entity; }
        explicit operator bool() const { return static_cast<bool>(m_entity); }
        bool operator==(const ComponentID&) const = default;

        // Both would turn into EntityIDs and compare, though a Health is never a camera
        template <typename U> requires (!std::is_same_v<U, T>)
        bool operator==(const ComponentID<U>&) const = delete;
    private:
        EntityID m_entity;
    };

    // The component is only looked at here, so a header can have a ComponentID of one that it only declares
    template <typename T> requires AuthoredComponent<T> || CodeComponentType<T>
    void Describe(TypeBuilder<ComponentID<T>>& type)
    {
        type.Named("Component reference").Is(EntityIdAccess{
            .Refers = &TypeOf<T>(),
            .Get = [](ConstAnyPtr value) { return EntityID(value.As<ComponentID<T>>()); },
            .Set = [](MutAnyPtr value, EntityID entity) { value.As<ComponentID<T>>() = ComponentID<T>(entity); } });
    }
}
