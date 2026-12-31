#pragma once
#include <unordered_map>
#include <vector>

#include <entt/entity/entity.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/physics_jolt/hull_edges.hpp>
#include <crimson/renderer/camera_data.hpp>
#include <crimson/scene/entity.hpp>

#include "crimson/editor/ui/types.hpp"

namespace crimson::editor
{
    // The solid icons the Scene view can draw, which are built in code
    enum class GizmoIconShape
    {
        Camera,
        Sun,
        Bulb,
        Spotlight
    };

    struct GizmoIcon
    {
        GizmoIconShape Shape;
        ui::Color Color;
    };

    // The gizmos of a frame, in the world, with what each belongs to. It has nothing of the GPU: the same list is drawn,
    // clicked in and tested.
    struct GizmoList
    {
        struct Line
        {
            glm::vec3 From;
            glm::vec3 To;
            ui::Color Color;
            entt::entity Entity = entt::null;
            bool Clickable = false; // a click on it selects the entity
        };

        struct Icon
        {
            glm::vec3 Position;
            GizmoIcon Look;
            entt::entity Entity = entt::null;
        };

        std::vector<Line> Lines;
        std::vector<Icon> Icons;

        void Clear()
        {
            Lines.clear();
            Icons.clear();
        }
    };

    // The edges of meshes, found once for each and kept until the mesh changes
    class MeshEdges
    {
    public:
        explicit MeshEdges(const AssetManager& assets) : m_assets(assets), m_changes(assets.ReadChanges<Mesh>()) {}

        // Forgets those of the meshes that changed since the last call
        void Sync();

        // Those of the mesh's convex hull, or of its own triangles. None for a mesh that isn't loaded. In the mesh's space.
        [[nodiscard]] const std::vector<HullEdge>& Of(MeshID mesh, bool hull);
    private:
        const AssetManager& m_assets;
        AssetChangeReader<Mesh> m_changes;
        std::unordered_map<AssetID, std::vector<HullEdge>> m_hulls;
        std::unordered_map<AssetID, std::vector<HullEdge>> m_exact;
    };

    // The space a component's gizmos are given in: the entity's position and rotation in the world, without its scale,
    // which is there to ask, as what a component's numbers cover can take a scale in its own way
    class GizmoFrame
    {
    public:
        explicit GizmoFrame(ConstEntity entity);

        [[nodiscard]] ConstEntity Entity() const { return m_entity; }
        [[nodiscard]] glm::vec3 Scale() const { return m_scale; }

        [[nodiscard]] glm::vec3 ToWorld(const glm::vec3& point) const { return m_position + m_rotation * point; }
        [[nodiscard]] glm::vec3 FromWorld(const glm::vec3& point) const { return glm::conjugate(m_rotation) * (point - m_position); }

        // Where a point of the entity's own space is, such as a mesh's vertex
        [[nodiscard]] glm::vec3 FromEntity(const glm::vec3& point) const;

        // A way, such as a drag, in the entity's own space
        [[nodiscard]] glm::vec3 ToEntity(const glm::vec3& offset) const;
    private:
        ConstEntity m_entity;
        glm::mat4 m_world;
        glm::vec3 m_position;
        glm::quat m_rotation;
        glm::vec3 m_scale;
    };

    // What a plugin draws a component's shapes with (TypePlugin::DrawGizmos): lines, in the color that was set
    class Gizmos : public GizmoFrame
    {
    public:
        Gizmos(ConstEntity entity, GizmoList& list, MeshEdges& edges, const CameraView& view, float gameAspect, bool clickable)
            : GizmoFrame(entity), m_list(list), m_edges(edges), m_view(view), m_gameAspect(gameAspect), m_clickable(clickable) {}

        void SetColor(const ui::Color& color) { m_color = color; }

        // Width over height of the Game view's picture, which is what a camera is seen with
        [[nodiscard]] float GameAspect() const { return m_gameAspect; }

        [[nodiscard]] const std::vector<HullEdge>& Edges(MeshID mesh, bool hull) { return m_edges.Of(mesh, hull); }

        void Line(const glm::vec3& from, const glm::vec3& to);

        // Around the center, from the first axis towards the second, which are unit and at right angles. Angles are in radians.
        void Arc(const glm::vec3& center, const glm::vec3& first, const glm::vec3& second, float radius, float from, float to);
        void Circle(const glm::vec3& center, const glm::vec3& first, const glm::vec3& second, float radius);

        void Box(const glm::vec3& center, const glm::vec3& halfExtents);
        // Three circles, and the outline as the view sees it, unless its eye is inside
        void Sphere(const glm::vec3& center, float radius);

        // Along Y
        void Capsule(const glm::vec3& center, float radius, float halfCylinder);
    private:
        GizmoList& m_list;
        MeshEdges& m_edges;
        const CameraView& m_view;
        float m_gameAspect;
        bool m_clickable;
        ui::Color m_color{ 1.0f, 1.0f, 1.0f, 1.0f };
    };
}
