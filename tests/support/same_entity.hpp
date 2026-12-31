#pragma once
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/reflection/type_registry.hpp>

namespace crimson::tests
{
    // Whether the entities are the same, by the registry's types' fields, its id, name and whether it is active, without
    // their children. What is worked out from them (the world transform) isn't a field, so it never counts.
    [[nodiscard]] inline bool SameEntity(ConstEntity a, ConstEntity b, const TypeRegistry& types)
    {
        if (a.Get<IdComponent>().Id != b.Get<IdComponent>().Id)
            return false;

        for (const TypeInfo& type : Components(types))
        {
            const ConstAnyPtr inA = a.Find(type);
            const ConstAnyPtr inB = b.Find(type);

            // Neither having it is the same too, though two empty pointers aren't equal
            if ((inA || inB) && !Equal(inA, inB))
                return false;
        }

        const auto* firstInstance = a.TryGet<SceneInstanceComponent>();
        const auto* secondInstance = b.TryGet<SceneInstanceComponent>();

        if (static_cast<bool>(firstInstance) != static_cast<bool>(secondInstance) || (firstInstance && firstInstance->Scene != secondInstance->Scene))
            return false;

        const auto* firstUnknown = a.TryGet<UnknownComponents>();
        const auto* secondUnknown = b.TryGet<UnknownComponents>();

        if (static_cast<bool>(firstUnknown) != static_cast<bool>(secondUnknown))
            return false;

        return !firstUnknown || firstUnknown->Components == secondUnknown->Components;
    }
}
