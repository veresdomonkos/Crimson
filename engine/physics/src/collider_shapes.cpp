#include "collider_shapes.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/ScaledShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/PhysicsSettings.h>

#include "jolt_convert.hpp"

namespace crimson
{
    static ColliderShapeResult ResultOf(const JPH::ShapeSettings& settings)
    {
        const JPH::ShapeSettings::ShapeResult result = settings.Create();
        if (result.HasError())
            return std::unexpected(std::string(result.GetError()));

        return JPH::RefConst<JPH::Shape>(result.Get());
    }

    static ColliderShapeResult MakeHull(const Mesh& mesh)
    {
        JPH::Array<JPH::Vec3> points;
        points.reserve(mesh.Vertices.size());
        for (const MeshVertex& vertex : mesh.Vertices)
            points.push_back(ToJolt(vertex.Position));

        return ResultOf(JPH::ConvexHullShapeSettings(points));
    }

    static ColliderShapeResult MakeExact(const Mesh& mesh)
    {
        JPH::VertexList vertices;
        vertices.reserve(mesh.Vertices.size());
        for (const MeshVertex& vertex : mesh.Vertices)
            vertices.push_back(JPH::Float3(vertex.Position.x, vertex.Position.y, vertex.Position.z));

        JPH::IndexedTriangleList triangles;
        triangles.reserve(mesh.Indices.size() / 3);
        for (std::size_t index = 0; index + 2 < mesh.Indices.size(); index += 3)
            triangles.push_back(JPH::IndexedTriangle(mesh.Indices[index], mesh.Indices[index + 1], mesh.Indices[index + 2]));

        return ResultOf(JPH::MeshShapeSettings(std::move(vertices), std::move(triangles)));
    }

    ColliderShapeResult ColliderShapes::Make(const ColliderComponent& collider, const glm::vec3& scale, bool dynamic)
    {
        constexpr float kFlat = 0.000001f;
        const glm::vec3 size = glm::abs(scale);

        if (std::min({ size.x, size.y, size.z }) < kFlat)
            return std::unexpected("its scale is 0");

        switch (collider.Shape)
        {
            case ColliderShape::Box:
            {
                const glm::vec3 half = 0.5f * collider.Size * size;
                const float smallest = std::min({ half.x, half.y, half.z });
                if (smallest <= 0.0f)
                    return std::unexpected("its size is 0");

                return ResultOf(JPH::BoxShapeSettings(ToJolt(half), std::min(JPH::cDefaultConvexRadius, smallest)));
            }
            case ColliderShape::Sphere:
                return ResultOf(JPH::SphereShapeSettings(collider.Radius * std::max({ size.x, size.y, size.z })));
            case ColliderShape::Capsule:
            {
                // Which is a sphere without a cylinder (CapsuleShapeSettings::Create)
                const float radius = collider.Radius * std::max(size.x, size.z);
                return ResultOf(JPH::CapsuleShapeSettings(std::max(0.5f * collider.Height * size.y - radius, 0.0f), radius));
            }
            case ColliderShape::Mesh:
            {
                const ColliderShapeResult mesh = MakeMesh(collider.Mesh, dynamic);
                if (!mesh || scale == glm::vec3(1.0f))
                    return mesh;

                return ResultOf(JPH::ScaledShapeSettings(mesh->GetPtr(), ToJolt(scale)));
            }
        }

        return std::unexpected("its shape isn't known");
    }

    ColliderShapeResult ColliderShapes::MakeMesh(MeshID mesh, bool hull)
    {
        if (!mesh)
            return std::unexpected("it has no mesh");

        auto& made = hull ? m_hulls : m_exact;
        if (const auto found = made.find(mesh); found != made.end())
            return found->second;

        const Mesh* asset = m_assets.Find(mesh);
        if (!asset)
            return std::unexpected("its mesh isn't loaded");

        return made.emplace(mesh, hull ? MakeHull(*asset) : MakeExact(*asset)).first->second;
    }
}
