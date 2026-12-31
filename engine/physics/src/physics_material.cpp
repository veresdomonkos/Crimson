#include "crimson/physics/physics_material.hpp"

#include <optional>

#include "crimson/assets/asset_manager.hpp"

namespace crimson
{
    void Describe(AssetBuilder<PhysicsMaterial>& material)
    {
        material.Named("PhysicsMaterial", "Physics Material")
            .File(".physmat")
            .Icon("footprints")
            .Export("friction", &PhysicsMaterial::Friction).Range(0.0f, 2.0f)
            .Export("bounciness", &PhysicsMaterial::Bounciness).Range(0.0f, 1.0f)
            .Creatable([](const AssetManager&) -> std::optional<PhysicsMaterial> { return PhysicsMaterial{}; });
    }
}
