#include "crimson/scene/scene_types.hpp"

#include "crimson/assets/material.hpp"
#include "crimson/assets/mesh.hpp"
#include "crimson/assets/physics_material.hpp"
#include "crimson/assets/shader.hpp"
#include "crimson/assets/texture.hpp"
#include "crimson/scene/components.hpp"
#include "crimson/scene/scene_asset.hpp"
#include "crimson/reflection/type_registry.hpp"

namespace crimson
{
    void RegisterSceneTypes(TypeRegistry& types)
    {
        types.Register<Texture>();
        types.Register<TextureImporter>();
        types.Register<Mesh>();
        types.Register<ObjImporter>();
        types.Register<Shader>();
        types.Register<ShaderImporter>();
        types.Register<Material>();
        types.Register<SceneAsset>();
        types.Register<GltfImporter>();
        // The name and the inactive tag come before the transform, so that a node's keys are written in this order
        types.Register<NameComponent>();
        types.Register<InactiveComponent>();
        types.Register<TransformComponent>();
        types.Register<LightComponent>();
        types.Register<CameraComponent>();
        types.Register<MeshRendererComponent>();
        types.Register<PhysicsMaterial>();
        types.Register<ColliderComponent>();
        types.Register<TriggerComponent>();
        types.Register<RigidBodyComponent>();
    }
}
