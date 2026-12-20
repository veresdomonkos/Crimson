#pragma once
#include <vector>

#include <entt/core/hashed_string.hpp>

#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/entity.hpp>

#include "scene_internal.hpp"

namespace crimson::tests
{
    // The values a component registered from data keeps for an entity, which sit in a pool of their own named by the type's
    // id. They are what the tests set and compare, as the fields only give them one at a time. Only for the scene library's
    // own tests, in tests/scene, as it reaches into the scene (runtime_fields.hpp is the public route).
    inline std::vector<RuntimeValue>& RuntimeValues(const TypeInfo& type, Entity entity)
    {
        auto& pool = SceneInternal::Registry(*entity.GetEntities()).storage<RuntimeComponent>(entt::hashed_string::value(type.Id.c_str()));
        return pool.get(entity.GetRaw()).Values;
    }
}
