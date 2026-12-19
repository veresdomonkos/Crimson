#pragma once

namespace crimson
{
    class TypeRegistry;

    // Lists the engine's own types, which are described next to each one: the assets', the scene's and the components'. The
    // order is the one they are listed and saved in, and a type refers to another by its id.
    void RegisterNativeTypes(TypeRegistry& types);
}
