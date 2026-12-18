#pragma once

namespace crimson
{
    class TypeRegistry;

    // Each of the engine's own types is registered by the file that has it
    void RegisterTextureTypes(TypeRegistry& types);
    void RegisterMeshTypes(TypeRegistry& types);
    void RegisterShaderTypes(TypeRegistry& types);
    void RegisterMaterialTypes(TypeRegistry& types);
    void RegisterSceneTypes(TypeRegistry& types);
    void RegisterGltfTypes(TypeRegistry& types);
    void RegisterNativeComponents(TypeRegistry& types);
}
