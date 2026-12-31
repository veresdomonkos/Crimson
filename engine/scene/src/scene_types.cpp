#include "crimson/scene/scene_types.hpp"

#include "crimson/scene/components.hpp"
#include "crimson/scene/scene_asset.hpp"
#include "crimson/reflection/type_registry.hpp"

namespace crimson
{
    void RegisterSceneTypes(TypeRegistry& types)
    {
        types.Register<SceneAsset>();
        types.Register<GltfImporter>();
        // The name and the inactive tag come before the transform, so that a node's keys are written in this order
        types.Register<NameComponent>();
        types.Register<InactiveComponent>();
        types.Register<TransformComponent>();
        types.Register<LightComponent>();
        types.Register<CameraComponent>();
        types.Register<MeshRendererComponent>();
    }
}
