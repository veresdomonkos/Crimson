#pragma once
#include "crimson/assets/asset_builder.hpp"
#include "crimson/assets/asset_id.hpp"

namespace crimson
{
    // What a .physmat file says: how a surface acts when it touches another. A collider without one has the values here, whose
    // friction holds a crate on a slope of about 26 degrees.
    struct PhysicsMaterial
    {
        float Friction = 0.5f;   // of two that touch, the root of their product counts
        float Bounciness = 0.0f; // of two that touch, the larger one counts, and 1 gives all of the speed back

        bool operator==(const PhysicsMaterial&) const = default;
    };

    void Describe(AssetBuilder<PhysicsMaterial>& material);

    using PhysicsMaterialID = TypedAssetID<PhysicsMaterial>;
}
