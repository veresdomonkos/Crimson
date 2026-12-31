#pragma once

namespace crimson
{
    class TypeRegistry;

    // Lists the types of the assets and of the scene, the components among them, which are described next to each one. The order is
    // the one they are listed and saved in, and a type refers to another by its id.
    void RegisterSceneTypes(TypeRegistry& types);
}
