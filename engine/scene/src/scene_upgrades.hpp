#pragma once
#include "crimson/assets/value_json.hpp"

// The history of the .scene format, oldest first: each brings the JSON of a file to the next version, and SceneAsset lists
// them. One that files were upgraded with doesn't change any more.

namespace crimson
{
    // Version 1 to 2: an entity's "rotation" was three angles in degrees, turning around X first, then Y, then Z. It is a
    // quaternion now, as x, y, z, w.
    void SceneRotationToQuaternion(Json& file);

    // Version 2 to 3: "entities" was a list of any number of entities at the top. There is one now, the "root", which is a new
    // one above what the file has, however many that is. An entity that is there can't be the root, as an instance of the scene
    // has a transform of its own, which would take the place of that entity's. The new one is at the origin and has nothing, so
    // everything stays where it was, also in scenes that place this one, whichever of the files is upgraded.
    void SceneEntitiesUnderRoot(Json& file);
}
