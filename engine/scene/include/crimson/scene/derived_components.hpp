#pragma once
#include <concepts>

#include <glm/glm.hpp>

namespace crimson
{
    // What the scene works out from the components that were set. It is read like any other component and always current, and
    // only the scene writes it, so files, copies and the Inspector never see it.

    // Where the entity is in the world, under its parents. Every entity has one.
    struct WorldTransformComponent
    {
        glm::mat4 Matrix{1.0f};
    };

    // The entity, or one it is under, has an InactiveComponent. A view leaves those out with entt::exclude.
    struct InactiveInHierarchyComponent {};

    template <typename T>
    concept DerivedComponent = std::same_as<T, WorldTransformComponent> || std::same_as<T, InactiveInHierarchyComponent>;
}
