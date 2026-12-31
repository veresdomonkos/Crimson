#include <algorithm>
#include <cmath>
#include <memory>

#include <crimson/physics/physics_components.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/entity.hpp>

#include "crimson/editor/gizmos/gizmos.hpp"
#include "crimson/editor/gizmos/handles.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "plugins.hpp"

namespace crimson::editor
{
    namespace
    {
        // The smallest a handle makes a size, a radius or a height, which is what the fields take
        constexpr float kMinShapeSize = 0.001f;

        // Physics takes a mesh as its convex hull for a body that it moves, and else as it is
        bool IsMovedByPhysics(ConstEntity entity)
        {
            while (entity)
            {
                if (const auto* body = entity.TryGet<RigidBodyComponent>())
                    return !body->Kinematic;

                entity = ConstEntity(entity.Get<RelationshipComponent>().Parent, entity.GetEntities());
            }

            return false;
        }

        float SmallestOf(const glm::vec3& scale)
        {
            const glm::vec3 size = glm::abs(scale);
            return std::min({ size.x, size.y, size.z });
        }

        // A handle on each end of the axis through the center
        template <typename Moved>
        void PointBothWays(Handles& handles, const glm::vec3& center, int axis, float distance, const Moved& moved)
        {
            for (const float way : { 1.0f, -1.0f })
            {
                glm::vec3 direction(0.0f);
                direction[axis] = way;

                if (const std::optional<float> dragged = handles.Point(center, direction, distance))
                    moved(direction, *dragged);
            }
        }

        // Of a component with a CollisionShape
        template <typename T> requires std::same_as<decltype(T::Shape), CollisionShape>
        class ShapePlugin final : public TypePlugin
        {
        public:
            explicit ShapePlugin(ui::Color color) : m_color(color) {}

            bool Handles(const TypeInfo& type) const override { return &type == &TypeOf<T>(); }
            bool HasShapes() const override { return true; }

            // As physics places it: around where CenterOf is in the world, as big as the scale makes it
            void DrawGizmos(Gizmos& gizmos, ConstAnyPtr component) const override
            {
                const CollisionShape& shape = component.As<T>().Shape;
                if (SmallestOf(gizmos.Scale()) < 0.000001f)
                    return;

                gizmos.SetColor(m_color);

                const ColliderDimensions dimensions = DimensionsOf(shape, gizmos.Scale());
                const glm::vec3 center = gizmos.FromEntity(CenterOf(shape));

                switch (shape.Type)
                {
                    case ColliderShape::Box:
                        gizmos.Box(center, dimensions.HalfExtents);
                        break;
                    case ColliderShape::Sphere:
                        gizmos.Sphere(center, dimensions.Radius);
                        break;
                    case ColliderShape::Capsule:
                        gizmos.Capsule(center, dimensions.Radius, dimensions.HalfCylinder);
                        break;
                    case ColliderShape::Mesh:
                        // A trigger's mesh is always its hull
                        for (const HullEdge& edge : gizmos.Edges(shape.Mesh, std::same_as<T, TriggerComponent> || IsMovedByPhysics(gizmos.Entity())))
                            gizmos.Line(gizmos.FromEntity(edge.From), gizmos.FromEntity(edge.To));
                        break;
                }
            }

            void EditGizmos(editor::Handles& handles, MutAnyPtr component) const override
            {
                CollisionShape& shape = component.As<T>().Shape;
                if (SmallestOf(handles.Scale()) < 0.000001f)
                    return;

                handles.SetColor(m_color);

                const ColliderDimensions dimensions = DimensionsOf(shape, handles.Scale());
                const glm::vec3 center = handles.FromEntity(CenterOf(shape));
                const glm::vec3 size = glm::abs(handles.Scale());

                switch (shape.Type)
                {
                    case ColliderShape::Box:
                        for (int axis = 0; axis < 3; ++axis)
                        {
                            const float half = dimensions.HalfExtents[axis];

                            // The side goes where it is dragged, and the opposite one stays, which moves the center
                            PointBothWays(handles, center, axis, half, [&](const glm::vec3& direction, float distance)
                            {
                                const float dragged = std::max((distance + half) * 0.5f, 0.5f * kMinShapeSize * size[axis]);
                                shape.Size[axis] = Dragged(shape.Size[axis], 2.0f * dragged / size[axis]);

                                // By what the size became, and in half steps, so the opposite side stays where it is
                                const float grown = 0.5f * shape.Size[axis] * size[axis] - half;
                                shape.Center = Dragged(shape.Center, shape.Center + handles.ToEntity(direction * grown), 0.0005f);
                            });
                        }
                        break;
                    case ColliderShape::Sphere:
                        for (int axis = 0; axis < 3; ++axis)
                        {
                            PointBothWays(handles, center, axis, dimensions.Radius, [&](const glm::vec3&, float distance)
                            {
                                shape.Radius = Dragged(shape.Radius, std::max(distance / std::max({ size.x, size.y, size.z }), kMinShapeSize));
                            });
                        }
                        break;
                    case ColliderShape::Capsule:
                        for (const int axis : { 0, 2 })
                        {
                            PointBothWays(handles, center, axis, dimensions.Radius, [&](const glm::vec3&, float distance)
                            {
                                shape.Radius = Dragged(shape.Radius, std::max(distance / std::max(size.x, size.z), kMinShapeSize));
                                shape.Height = std::max(shape.Height, 2.0f * shape.Radius);
                            });
                        }

                        PointBothWays(handles, center, 1, dimensions.HalfCylinder + dimensions.Radius, [&](const glm::vec3&, float distance)
                        {
                            shape.Height = std::max(Dragged(shape.Height, 2.0f * distance / size.y), 2.0f * shape.Radius);
                        });
                        break;
                    case ColliderShape::Mesh:
                        break;
                }
            }
        private:
            ui::Color m_color;
        };
    }

    std::unique_ptr<TypePlugin> MakeColliderPlugin()
    {
        return std::make_unique<ShapePlugin<ColliderComponent>>(ui::theme::KindPhysics);
    }

    std::unique_ptr<TypePlugin> MakeTriggerPlugin()
    {
        return std::make_unique<ShapePlugin<TriggerComponent>>(ui::theme::GizmoTrigger);
    }
}
