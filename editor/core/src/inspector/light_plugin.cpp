#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

#include <glm/gtc/constants.hpp>

#include <crimson/scene/components.hpp>

#include "crimson/editor/gizmos/gizmos.hpp"
#include "crimson/editor/gizmos/handles.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "plugins.hpp"

namespace crimson::editor
{
    namespace
    {
        // As the fields' ranges are
        constexpr float kMinRange = 0.01f;
        constexpr float kMaxRange = 10000.0f;
        constexpr float kMinCone = 1.0f;
        constexpr float kMaxCone = 89.0f;

        constexpr std::array<glm::vec3, 4> kSides = { { { 1.0f, 0.0f, 0.0f }, { -1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, -1.0f, 0.0f } } };

        // Between those, for a spot's inner angle, whose handles then never lie on the outer one's
        constexpr float kHalfRoot = glm::one_over_root_two<float>();
        constexpr std::array<glm::vec3, 4> kDiagonals = { {
            { kHalfRoot, kHalfRoot, 0.0f }, { -kHalfRoot, kHalfRoot, 0.0f }, { -kHalfRoot, -kHalfRoot, 0.0f }, { kHalfRoot, -kHalfRoot, 0.0f }
        } };

        // Of the end of a spot's cone, which is as far along its axis as its range
        float ConeRadius(float range, float degrees)
        {
            return range * std::tan(glm::radians(degrees));
        }

        class LightPlugin final : public TypePlugin
        {
        public:
            bool Handles(const TypeInfo& type) const override { return &type == &TypeOf<LightComponent>(); }
            bool HasIcon() const override { return true; }

            std::optional<GizmoIcon> IconOfGizmo(ConstAnyPtr component) const override
            {
                const LightType type = component.As<LightComponent>().Type;
                const GizmoIconShape shape = type == LightType::Directional ? GizmoIconShape::Sun
                    : type == LightType::Point ? GizmoIconShape::Bulb : GizmoIconShape::Spotlight;

                return GizmoIcon{ shape, ui::theme::KindLight };
            }
            bool HasShapes() const override { return true; }

            // A light points along its -Z axis
            void DrawGizmos(Gizmos& gizmos, ConstAnyPtr component) const override
            {
                const auto& light = component.As<LightComponent>();
                const glm::vec3 x(1.0f, 0.0f, 0.0f), y(0.0f, 1.0f, 0.0f), forward(0.0f, 0.0f, -1.0f);
                gizmos.SetColor(ui::theme::KindLight);

                switch (light.Type)
                {
                    case LightType::Directional:
                    {
                        // Parallel rays from around a circle, as its light falls
                        constexpr float kRadius = 0.35f;
                        constexpr float kLength = 1.5f;
                        constexpr int kRays = 6;

                        gizmos.Circle(glm::vec3(0.0f), x, y, kRadius);
                        for (int ray = 0; ray < kRays; ++ray)
                        {
                            const float angle = glm::two_pi<float>() * static_cast<float>(ray) / kRays;
                            const glm::vec3 from = (x * std::cos(angle) + y * std::sin(angle)) * kRadius;
                            gizmos.Line(from, from + forward * kLength);
                        }
                        break;
                    }
                    case LightType::Point:
                        gizmos.Sphere(glm::vec3(0.0f), light.Range);
                        break;
                    case LightType::Spot:
                    {
                        const glm::vec3 end = forward * light.Range;
                        const float outer = ConeRadius(light.Range, light.OuterConeDegrees);

                        gizmos.Circle(end, x, y, outer);
                        for (const glm::vec3& side : kSides)
                            gizmos.Line(glm::vec3(0.0f), end + side * outer);

                        gizmos.SetColor(ui::WithAlpha(ui::theme::KindLight, 0.45f));
                        gizmos.Circle(end, x, y, ConeRadius(light.Range, light.InnerConeDegrees));
                        break;
                    }
                }
            }

            void EditGizmos(editor::Handles& handles, MutAnyPtr component) const override
            {
                auto& light = component.As<LightComponent>();
                const glm::vec3 forward(0.0f, 0.0f, -1.0f);
                handles.SetColor(ui::theme::KindLight);

                const auto rangeHandle = [&](const glm::vec3& direction)
                {
                    if (const std::optional<float> range = handles.Point(glm::vec3(0.0f), direction, light.Range))
                        light.Range = std::clamp(Dragged(light.Range, *range), kMinRange, kMaxRange);
                };

                if (light.Type == LightType::Point)
                {
                    for (int axis = 0; axis < 3; ++axis)
                    {
                        glm::vec3 direction(0.0f);
                        direction[axis] = 1.0f;

                        rangeHandle(direction);
                        rangeHandle(-direction);
                    }
                }
                else if (light.Type == LightType::Spot)
                {
                    rangeHandle(forward);

                    // The angle that a handle on the rim of the end is dragged to
                    const auto angleHandle = [&](const glm::vec3& side, float degrees) -> std::optional<float>
                    {
                        const std::optional<float> radius = handles.Point(forward * light.Range, side, ConeRadius(light.Range, degrees));
                        if (!radius)
                            return std::nullopt;

                        return glm::degrees(std::atan2(std::max(*radius, 0.0f), light.Range));
                    };

                    for (const glm::vec3& side : kSides)
                    {
                        if (const std::optional<float> degrees = angleHandle(side, light.OuterConeDegrees))
                        {
                            light.OuterConeDegrees = std::clamp(Dragged(light.OuterConeDegrees, *degrees), kMinCone, kMaxCone);
                            light.InnerConeDegrees = std::min(light.InnerConeDegrees, light.OuterConeDegrees);
                        }
                    }

                    for (const glm::vec3& diagonal : kDiagonals)
                    {
                        // A drag stops short of the axis, where the range handle would take these over
                        const float least = glm::degrees(std::atan(0.15f * std::tan(glm::radians(light.OuterConeDegrees))));

                        if (const std::optional<float> degrees = angleHandle(diagonal, light.InnerConeDegrees))
                            light.InnerConeDegrees = std::clamp(Dragged(light.InnerConeDegrees, *degrees), least, light.OuterConeDegrees);
                    }
                }
            }
        };
    }

    std::unique_ptr<TypePlugin> MakeLightPlugin()
    {
        return std::make_unique<LightPlugin>();
    }
}
