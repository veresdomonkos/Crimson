#include <array>
#include <cmath>
#include <memory>

#include <crimson/scene/components.hpp>

#include "crimson/editor/gizmos/gizmos.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "plugins.hpp"

namespace crimson::editor
{
    namespace
    {
        // Half the size of what the camera sees at this distance
        glm::vec2 HalfViewAt(const CameraComponent& camera, float distance, float aspect)
        {
            const float half = camera.Projection == CameraProjection::Perspective
                ? distance * std::tan(glm::radians(camera.FieldOfViewDegrees) * 0.5f)
                : camera.OrthographicSize;

            return { half * aspect, half };
        }

        class CameraPlugin final : public TypePlugin
        {
        public:
            bool Handles(const TypeInfo& type) const override { return &type == &TypeOf<CameraComponent>(); }
            bool HasIcon() const override { return true; }
            std::optional<GizmoIcon> IconOfGizmo(ConstAnyPtr) const override { return GizmoIcon{ GizmoIconShape::Camera, ui::theme::KindCamera }; }
            bool HasShapes() const override { return true; }

            // Its frustum, which for an orthographic one is a box. It looks along -Z.
            void DrawGizmos(Gizmos& gizmos, ConstAnyPtr component) const override
            {
                const auto& camera = component.As<CameraComponent>();
                gizmos.SetColor(ui::theme::KindCamera);

                std::array<std::array<glm::vec3, 4>, 2> ends;
                const std::array distances = { camera.NearClip, camera.FarClip };

                for (size_t end = 0; end < 2; ++end)
                {
                    const glm::vec2 half = HalfViewAt(camera, distances[end], gizmos.GameAspect());
                    const float z = -distances[end];
                    ends[end] = { glm::vec3(-half.x, -half.y, z), glm::vec3(half.x, -half.y, z), glm::vec3(half.x, half.y, z), glm::vec3(-half.x, half.y, z) };
                }

                for (size_t corner = 0; corner < 4; ++corner)
                {
                    gizmos.Line(ends[0][corner], ends[0][(corner + 1) % 4]);
                    gizmos.Line(ends[1][corner], ends[1][(corner + 1) % 4]);
                    gizmos.Line(ends[0][corner], ends[1][corner]);
                }
            }
        };
    }

    std::unique_ptr<TypePlugin> MakeCameraPlugin()
    {
        return std::make_unique<CameraPlugin>();
    }
}
