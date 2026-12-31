#include "crimson/assets/asset_types.hpp"

#include "crimson/assets/material.hpp"
#include "crimson/assets/mesh.hpp"
#include "crimson/assets/shader.hpp"
#include "crimson/assets/texture.hpp"
#include "crimson/reflection/type_registry.hpp"

namespace crimson
{
    void RegisterAssetTypes(TypeRegistry& types)
    {
        types.Register<Texture>();
        types.Register<TextureImporter>();
        types.Register<Mesh>();
        types.Register<ObjImporter>();
        types.Register<Shader>();
        types.Register<ShaderImporter>();
        types.Register<Material>();
    }
}
