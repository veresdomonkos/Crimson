#pragma once

namespace crimson
{
    class TypeRegistry;

    // Lists the behaviours and scopes that are built into the engine. They are in this library, as it can use the physics and all that
    // is below it.
    void RegisterPhysicsTypes(TypeRegistry& types);
}
