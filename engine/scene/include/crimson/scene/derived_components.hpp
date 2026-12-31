#pragma once
#include <concepts>
#include <type_traits>

#include <glm/glm.hpp>

namespace crimson
{
    // What the scene works out from the components that were set. It is read like any other component and always current, and
    // only the scene writes it, so files, copies and the Inspector never see it.

    // Where the entity is in the world, under its parents. Every entity has one.
    struct WorldTransformComponent
    {
        glm::mat4 Matrix{1.0f};

        // In the world
        [[nodiscard]] glm::vec3 Position() const { return glm::vec3(Matrix[3]); }
    };

    // The entity, or one it is under, has an InactiveComponent. A view leaves those out with entt::exclude.
    struct InactiveInHierarchyComponent {};

    // The entity is destroyed soon, with what is under it: a running scene does that only when nothing is in the middle of using
    // it. Nothing calls it any more until then, and it can't be moved.
    struct LeavingComponent {};

    // Also when it is named with const, as a view of what is only read often does
    template <typename T>
    concept DerivedComponent = std::same_as<std::remove_const_t<T>, WorldTransformComponent> ||
        std::same_as<std::remove_const_t<T>, InactiveInHierarchyComponent>;
}
