#pragma once
#include <functional>
#include <optional>
#include <string_view>

#include <nlohmann/json.hpp>

#include "crimson/assets/asset_fields.hpp"
#include "crimson/scene/entity_fields.hpp"
#include "crimson/scene/scene_entities.hpp"

namespace crimson
{
    // The entities of a scene file, nested the way the hierarchy is, which are read straight into the entities and written
    // from them. Which fields a component has is the component registry's to say, so its components are read and written
    // through it, and one that isn't registered is kept as it was in UnknownComponents.
    //
    // The nesting is version 1 of the format, and the same text as it has always been.
    template <>
    struct TypeDescription<SceneEntities>
    {
        static constexpr std::string_view kId = "scene_entities";
        static constexpr std::string_view kName = "Entities";

        // A broken one throws, which makes the file fail to read. Every entity needs an id.
        static bool Read(const nlohmann::ordered_json& j, SceneEntities& entities, const FieldReadContext& context);

        // Without the entities that came from an instance, which only the instance has, and what is under an instance. The
        // document is the DocumentContext.
        static std::optional<nlohmann::ordered_json> Write(const SceneEntities& entities, ConstAnyPtr document);

        // The asset fields of the components that are registered (those of the others can't be told from other values), and
        // every entity's instance, in the children too
        static bool WalkReferences(nlohmann::ordered_json& j, const DocumentContext& context, const RefVisitor& visit);

        // Every entity needs an id, and this gives the ones that lack it, first among their keys as Write has it
        static bool FillIds(nlohmann::ordered_json& j);

        // The assets the components of the entities refer to, and the scenes of their instances, not counting what is inside
        // an instance
        static void ForEachReference(const SceneEntities& entities, const DocumentContext& context, const std::function<void(AssetID)>& visit);

        // The entity ids their components hold, pointed at other entities, which is what a copy of entities does to the ones
        // that name each other. What came from an instance keeps its scene's ids, and the components that aren't registered
        // are left alone, as their ids can't be told from other values.
        static bool RetargetEntities(SceneEntities& entities, const TypeRegistry& types, const EntityRetarget& retarget);

        // What the components' fields refer to, and the ids their entities need, are the registry's types' to say
        static void Describe(TypeBuilder<SceneEntities>& type)
        {
            type.With(ReferenceFacet{
                .WalkReferences = &WalkReferences,
                .ForEachReference = [](ConstAnyPtr value, const DocumentContext& context, const std::function<void(AssetID)>& visit)
                {
                    ForEachReference(value.As<SceneEntities>(), context, visit);
                },
                .FillIds = &FillIds });
        }
    };
}
