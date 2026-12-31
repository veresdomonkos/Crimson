#pragma once

namespace crimson
{
    class TypeRegistry;

    // Lists the physics material and the components of physics. The behaviours and scopes that are built into the engine go here too,
    // each as a line like types.Register<Turret>(), as this library can use the physics and all that is below it.
    void RegisterPhysicsTypes(TypeRegistry& types);
}
