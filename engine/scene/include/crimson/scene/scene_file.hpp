#pragma once
#include <functional>

#include "crimson/assets/value_json.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/scene_entities.hpp"

namespace crimson
{
    // The entities of a scene file, nested the way the hierarchy is, which are read straight into the entities and written
    // from them. The root is one object, with the others in its "children". It is what a SceneAsset's file holds besides its
    // fields (AssetBody), and the clipboard has a list like that of the children. A component is a value like any other, and
    // one that isn't registered is kept as it was in UnknownComponents.
    //
    // What they have been in older files is up to the upgrades of SceneAsset, so this only knows the newest version.
    namespace scene_entities
    {
        // A broken one throws, which makes the file fail to read. Every entity needs an id.
        void Read(const Json& root, SceneEntities& entities, const ReadPlace& at);

        // Without what came from an instance's scene: its components but the inline ones, and what is under it
        [[nodiscard]] Json Write(const SceneEntities& entities, const AssetDatabase& assets);

        // The same for a list of entities, which are made under the parent after what it has, and for all that is under it
        void ReadUnder(const Json& list, Entity parent, const ReadPlace& at);
        [[nodiscard]] Json WriteUnder(ConstEntity parent, const AssetDatabase& assets);

        // Every component that Write writes, and the scenes of the instances
        void VisitValues(const SceneEntities& entities, const TypeRegistry& types, const std::function<void(ConstAnyPtr value)>& visit);

        // The same in the JSON, in the children too. Components that aren't registered are left out, as what they hold can't be told.
        void VisitJson(Json& root, const TypeRegistry& types, const std::function<void(const TypeInfo& type, Json& value)>& visit);

        // Every entity needs an id of its own, and this gives one to those that lack it, first among their keys as Write has
        // it. Of two with the same id, as a merge by hand can leave, the first keeps it. Returns whether any was given.
        bool FillIds(Json& root);
    }
}
