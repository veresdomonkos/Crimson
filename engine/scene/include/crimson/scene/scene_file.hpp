#pragma once
#include <functional>

#include "crimson/assets/value_json.hpp"
#include "crimson/scene/scene_entities.hpp"

namespace crimson
{
    // The entities of a scene file, nested the way the hierarchy is, which are read straight into the entities and written
    // from them. They are what a SceneAsset's file holds besides its fields (AssetBody), and what the clipboard does. A
    // component is a value like any other, and one that isn't registered is kept as it was in UnknownComponents.
    //
    // What they have been in older files is up to the upgrades of SceneAsset, so this only knows the newest version.
    namespace scene_entities
    {
        // A broken one throws, which makes the file fail to read. Every entity needs an id.
        void Read(const Json& json, SceneEntities& entities, const ReadPlace& at);

        // Without the entities that came from an instance, which only the instance has, and what is under an instance
        [[nodiscard]] Json Write(const SceneEntities& entities, const AssetDatabase& assets);

        // Every component of the entities, and the scenes of their instances, not counting what is inside an instance
        void VisitValues(const SceneEntities& entities, const TypeRegistry& types, const std::function<void(ConstAnyPtr value)>& visit);

        // The same in the JSON, in the children too. Components that aren't registered are left out, as what they hold can't be told.
        void VisitJson(Json& json, const TypeRegistry& types, const std::function<void(const TypeInfo& type, Json& value)>& visit);

        // Every entity needs an id of its own, and this gives one to those that lack it, first among their keys as Write has
        // it. Of two with the same id, as a merge by hand can leave, the first keeps it. Returns whether any was given.
        bool FillIds(Json& json);
    }
}
