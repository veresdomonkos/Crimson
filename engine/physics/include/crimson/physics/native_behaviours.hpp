#pragma once

namespace crimson
{
    class TypeRegistry;

    // Lists the behaviours and scopes that are built into the engine, for a project to have them besides the types of
    // RegisterNativeTypes. Here, as this is the engine's highest library, so they can use all of it.
    void RegisterNativeBehaviours(TypeRegistry& types);
}
