#pragma once
#include "crimson/types/persistent_id.hpp"

namespace crimson
{
    // The persistent id of one of the project's collision layers, which stays the same when the layer is renamed
    using CollisionLayerID = PersistentID<struct CollisionLayerTag>;
}
