#pragma once

namespace crimson
{
    class TypeRegistry;

    // Lists the scene asset, its importer and the components of this library, which are described next to each one. The order is
    // the one they are listed and saved in.
    void RegisterSceneTypes(TypeRegistry& types);
}
