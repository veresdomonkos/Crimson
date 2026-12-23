#pragma once
#include "crimson/assets/value_json.hpp"

// The history of the .scene format, oldest first: each brings the JSON of a file to the next version, and SceneAsset lists
// them. One that files were upgraded with doesn't change any more.

namespace crimson::scene_upgrades
{
    // Version 1 to 2: an entity's "rotation" was three angles in degrees, turning around X first, then Y, then Z. It is a
    // quaternion now, as x, y, z, w.
    void RotationToQuaternion(Json& file);
}
