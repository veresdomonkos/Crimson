#include "crimson/editor/gizmos/gizmos.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <tuple>
#include <utility>

#include <glm/gtc/constants.hpp>

#include <crimson/scene/components.hpp>
#include <crimson/scene/derived_components.hpp>

namespace crimson::editor
{
    // Of a full circle
    constexpr int kSegments = 48;

    // The edges of the mesh's triangles, each once, also where vertices are split for their normals or coordinates
    static std::vector<HullEdge> TriangleEdges(const Mesh& mesh)
    {
        std::map<std::tuple<float, float, float>, uint32_t> corners;
        std::vector<uint32_t> cornerOf;
        cornerOf.reserve(mesh.Vertices.size());

        for (const MeshVertex& vertex : mesh.Vertices)
        {
            const auto next = static_cast<uint32_t>(corners.size());
            cornerOf.push_back(corners.try_emplace({ vertex.Position.x, vertex.Position.y, vertex.Position.z }, next).first->second);
        }

        std::set<std::pair<uint32_t, uint32_t>> found;
        std::vector<HullEdge> edges;

        for (size_t index = 0; index + 2 < mesh.Indices.size(); index += 3)
        {
            for (size_t side = 0; side < 3; ++side)
            {
                const uint32_t from = mesh.Indices[index + side];
                const uint32_t to = mesh.Indices[index + (side + 1) % 3];

                if (found.emplace(std::min(cornerOf[from], cornerOf[to]), std::max(cornerOf[from], cornerOf[to])).second)
                    edges.push_back({ mesh.Vertices[from].Position, mesh.Vertices[to].Position });
            }
        }

        return edges;
    }

    void MeshEdges::Sync()
    {
        const AssetChanges<Mesh> changes = m_changes.Take();

        for (const auto* ids : { &changes.Added, &changes.Changed, &changes.Removed })
        {
            for (const AssetID id : *ids)
            {
                m_hulls.erase(id);
                m_exact.erase(id);
            }
        }
    }

    const std::vector<HullEdge>& MeshEdges::Of(MeshID mesh, bool hull)
    {
        static const std::vector<HullEdge> s_none;

        auto& made = hull ? m_hulls : m_exact;
        if (const auto found = made.find(mesh); found != made.end())
            return found->second;

        const Mesh* asset = m_assets.Find(mesh);
        if (!asset)
            return s_none;

        return made.emplace(mesh, hull ? HullEdgesOf(*asset) : TriangleEdges(*asset)).first->second;
    }

    GizmoFrame::GizmoFrame(ConstEntity entity)
        : m_entity(entity), m_world(entity.Get<WorldTransformComponent>().Matrix)
    {
        // The way physics takes a matrix apart
        TransformComponent parts;
        parts.SetFromMatrix(m_world);

        m_position = parts.Position;
        m_rotation = parts.Rotation;
        m_scale = parts.Scale;
    }

    glm::vec3 GizmoFrame::FromEntity(const glm::vec3& point) const
    {
        return FromWorld(glm::vec3(m_world * glm::vec4(point, 1.0f)));
    }

    glm::vec3 GizmoFrame::ToEntity(const glm::vec3& offset) const
    {
        const glm::mat3 linear(m_world);

        // A flat one has no way back
        return glm::determinant(linear) == 0.0f ? glm::vec3(0.0f) : glm::inverse(linear) * (m_rotation * offset);
    }

    void Gizmos::Line(const glm::vec3& from, const glm::vec3& to)
    {
        m_list.Lines.push_back({ ToWorld(from), ToWorld(to), m_color, Entity().GetRaw(), m_clickable });
    }

    void Gizmos::Arc(const glm::vec3& center, const glm::vec3& first, const glm::vec3& second, float radius, float from, float to)
    {
        const int steps = std::max(1, static_cast<int>(std::ceil(std::abs(to - from) / glm::two_pi<float>() * kSegments)));
        const auto at = [&](int step)
        {
            const float angle = glm::mix(from, to, static_cast<float>(step) / static_cast<float>(steps));
            return center + (first * std::cos(angle) + second * std::sin(angle)) * radius;
        };

        for (int step = 0; step < steps; ++step)
            Line(at(step), at(step + 1));
    }

    void Gizmos::Circle(const glm::vec3& center, const glm::vec3& first, const glm::vec3& second, float radius)
    {
        Arc(center, first, second, radius, 0.0f, glm::two_pi<float>());
    }

    void Gizmos::Box(const glm::vec3& center, const glm::vec3& halfExtents)
    {
        std::array<glm::vec3, 8> corners;
        for (int corner = 0; corner < 8; ++corner)
        {
            const glm::vec3 side((corner & 1) ? 1.0f : -1.0f, (corner & 2) ? 1.0f : -1.0f, (corner & 4) ? 1.0f : -1.0f);
            corners[corner] = center + halfExtents * side;
        }

        // Each pair of corners that differ along one axis
        for (int corner = 0; corner < 8; ++corner)
        {
            for (const int axis : { 1, 2, 4 })
            {
                if (!(corner & axis))
                    Line(corners[corner], corners[corner | axis]);
            }
        }
    }

    void Gizmos::Sphere(const glm::vec3& center, float radius)
    {
        const glm::vec3 x(1.0f, 0.0f, 0.0f), y(0.0f, 1.0f, 0.0f), z(0.0f, 0.0f, 1.0f);

        Circle(center, x, y, radius);
        Circle(center, x, z, radius);
        Circle(center, z, y, radius);

        // The outline is where the lines of sight touch the sphere
        const glm::mat4 viewToWorld = glm::inverse(m_view.View);
        const glm::vec3 middle = ToWorld(center);
        glm::vec3 toEye = glm::normalize(glm::vec3(viewToWorld[2]));
        float nearer = 0.0f; // how far the circle is from the middle, towards the eye
        float across = radius;

        // With perspective the lines meet in the eye, and else they all run the way the camera looks
        if (m_view.Projection[3][3] == 0.0f)
        {
            const glm::vec3 offset = glm::vec3(viewToWorld[3]) - middle;
            const float distance = glm::length(offset);
            if (distance <= radius)
                return;

            const float share = radius / distance;
            toEye = offset / distance;
            nearer = radius * share;
            across = radius * std::sqrt(1.0f - share * share);
        }

        const glm::vec3 facing = FromWorld(middle + toEye) - center;
        const glm::vec3 first = glm::normalize(glm::cross(facing, std::abs(facing.y) < 0.9f ? y : x));

        Circle(center + facing * nearer, first, glm::cross(facing, first), across);
    }

    void Gizmos::Capsule(const glm::vec3& center, float radius, float halfCylinder)
    {
        const glm::vec3 x(1.0f, 0.0f, 0.0f), y(0.0f, 1.0f, 0.0f), z(0.0f, 0.0f, 1.0f);
        const glm::vec3 top = center + y * halfCylinder;
        const glm::vec3 bottom = center - y * halfCylinder;
        constexpr float kHalfTurn = glm::pi<float>();

        Circle(top, x, z, radius);
        Circle(bottom, x, z, radius);

        for (const glm::vec3& side : { x, z })
        {
            Arc(top, side, y, radius, 0.0f, kHalfTurn);
            Arc(bottom, side, -y, radius, 0.0f, kHalfTurn);

            Line(top + side * radius, bottom + side * radius);
            Line(top - side * radius, bottom - side * radius);
        }
    }
}
