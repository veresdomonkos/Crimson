#include "crimson/types/type_registry.hpp"

#include "types/native_types.hpp"

namespace crimson
{
    // The order is only the one things are listed in, as a type refers to another by its key
    void RegisterNativeTypes(TypeRegistry& types)
    {
        RegisterTextureTypes(types);
        RegisterMeshTypes(types);
        RegisterShaderTypes(types);
        RegisterMaterialTypes(types);
        RegisterSceneTypes(types);
        RegisterGltfTypes(types);
        RegisterNativeComponents(types);
    }
}
