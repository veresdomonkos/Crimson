#pragma once
#include "crimson/reflection/persistent_id.hpp"

namespace crimson
{
    // The persistent id of an entity of a scene, which means nothing outside that scene
    using EntityID = PersistentID<struct EntityTag>;
}
