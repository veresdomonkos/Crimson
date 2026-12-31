#pragma once
#include <Jolt/Jolt.h>

#include <expected>
#include <string>
#include <unordered_map>

#include <Jolt/Physics/Collision/Shape/Shape.h>
#include <glm/glm.hpp>

#include "crimson/assets/asset_manager.hpp"
#include "crimson/assets/mesh.hpp"
#include "crimson/physics/physics_components.hpp"

namespace crimson
{
    using ColliderShapeResult = std::expected<JPH::RefConst<JPH::Shape>, std::string>;

    // Makes the shapes of colliders, and keeps those of meshes
    class ColliderShapes
    {
    public:
        explicit ColliderShapes(const AssetManager& assets) : m_assets(assets) {}

        // The shape around its own middle, with the scale in it. The error says what is wrong with the collider. A mesh is a
        // convex hull for a dynamic body, as Jolt doesn't collide two exact ones.
        [[nodiscard]] ColliderShapeResult Make(const CollisionShape& collider, const glm::vec3& scale, bool dynamic);

        // For a mesh that changed
        void Forget(AssetID mesh) { m_exact.erase(mesh); m_hulls.erase(mesh); }
    private:
        [[nodiscard]] ColliderShapeResult MakeMesh(MeshID mesh, bool hull);
    private:
        const AssetManager& m_assets;

        // Without a scale, which is put around it
        std::unordered_map<AssetID, ColliderShapeResult> m_exact;
        std::unordered_map<AssetID, ColliderShapeResult> m_hulls;
    };
}
