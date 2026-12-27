#include "crimson/editor/panels/scene_viewport_panel.hpp"

#include <algorithm>
#include <filesystem>

#include <format>
#include <optional>

#include "crimson/editor/panels/asset_drag.hpp"
#include "crimson/editor/panels/asset_drop.hpp"
#include "crimson/editor/panels/entity_look.hpp"
#include "crimson/editor/rotation_angles.hpp"
#include "crimson/editor/ui/cards.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/gizmo.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    // Where the mouse points on the ground, unless it points above the horizon
    static glm::vec3 GetDropPosition(const glm::vec3& origin, const glm::vec3& direction)
    {
        constexpr float kDistanceWithoutGround = 5.0f;

        const float toGround = direction.y < -0.0001f ? -origin.y / direction.y : -1.0f;
        return origin + direction * (toGround > 0.0f ? toGround : kDistanceWithoutGround);
    }

    SceneViewportPanel::SceneViewportPanel(ViewTarget& target, EditorContext& context, SceneView& view)
        : CameraViewPanel({ .Title = "Scene", .Icon = ui::icons::kScene, .Slot = ui::DockSlot::Center, .FillsWindow = true }, target),
          m_context(context), m_view(view)
    {
        // While flying, the same keys move the camera
        const auto notFlying = [] { return !ui::input::MouseDown(MouseButton::Right); };

        AddCommand({ .Shortcuts = { { Key::W } }, .Enabled = notFlying, .Run = [this] { m_tool = ui::GizmoTool::Move; } });
        AddCommand({ .Shortcuts = { { Key::E } }, .Enabled = notFlying, .Run = [this] { m_tool = ui::GizmoTool::Rotate; } });
        AddCommand({ .Shortcuts = { { Key::R } }, .Enabled = notFlying, .Run = [this] { m_tool = ui::GizmoTool::Scale; } });
    }

    void SceneViewportPanel::OnImageDrawn(glm::vec2 position, glm::vec2 size)
    {
        HandleAssetDrop(position, size);

        // Left clicks focus a window by themselves, but flying starts with a right click
        if (IsHovered() && ui::input::MouseClicked(MouseButton::Right))
            Show();

        DrawGizmo(position, size);
        HandlePicking(position, size);
        DrawTools(position, size);
    }

    void SceneViewportPanel::HandlePicking(glm::vec2 position, glm::vec2 size)
    {
        if (!IsHovered() || !ui::input::MouseClicked(MouseButton::Left) || HasModifier(ui::input::Modifiers(), KeyModifiers::Alt))
            return;

        // These clicks belong to the gizmo and what lies over the picture. A viewport image doesn't count as a hovered item.
        if (ui::input::IsAnyItemHovered() || (m_context.Session.GetSelected() && ui::IsOverGizmo()))
            return;

        glm::vec3 origin;
        glm::vec3 direction;
        if (!GetRayUnderMouse(position, size, origin, direction))
            return;

        const Scene& scene = m_context.Session.GetScene();
        const std::optional<RaycastHit> hit = scene.Raycast(origin, direction, m_context.Session.GetAssets());
        ConstEntity entity = hit ? hit->Entity : ConstEntity{};

        // What is inside an instance can't be changed here, so a click means the instance
        while (entity && entity.Has<InstancedComponent>())
            entity = scene.GetEntity(entity.Get<RelationshipComponent>().Parent);

        m_context.Session.SelectEntity(entity);
    }

    bool SceneViewportPanel::GetRayUnderMouse(glm::vec2 position, glm::vec2 size, glm::vec3& origin, glm::vec3& direction) const
    {
        const glm::vec2 uv = (ui::input::MousePosition() - position) / size;

        // The bars around the image aren't part of the scene
        if (uv.x < 0.0f || uv.x > 1.0f || uv.y < 0.0f || uv.y > 1.0f)
            return false;

        const CameraView view = m_view.GetView(m_context.Session.GetScene());
        const glm::mat4 clipToWorld = glm::inverse(view.GetViewProj());

        // The panel shows the image flipped, so the top of it is the top of clip space
        const glm::vec2 ndc(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
        const glm::vec4 nearPoint = clipToWorld * glm::vec4(ndc, 0.0f, 1.0f);
        const glm::vec4 farPoint = clipToWorld * glm::vec4(ndc, 1.0f, 1.0f);

        origin = glm::vec3(nearPoint) / nearPoint.w;
        direction = glm::normalize(glm::vec3(farPoint) / farPoint.w - origin);
        return true;
    }

    void SceneViewportPanel::HandleAssetDrop(glm::vec2 position, glm::vec2 size)
    {
        AssetID dropped;

        for (const TypeInfo& type : AssetTypes(m_context.Session.GetTypes()))
        {
            if (!asset_drop::Takes(m_context, type))
                continue;

            if (const AssetID id = asset_drag::AcceptOnLastItem(m_context.Session.GetAssets().Database(), type))
                dropped = id;
        }

        if (!dropped)
            return;

        glm::vec3 origin;
        glm::vec3 direction;
        if (!GetRayUnderMouse(position, size, origin, direction))
            return;

        m_context.Deferred.emplace_back([this, dropped, origin, direction]
        {
            const AssetInfo* info = m_context.Session.GetAssets().Database().GetInfo(dropped);
            if (!info)
                return;

            if (asset_drop::MakesEntity(m_context, *info->Type))
                asset_drop::MakeAt(m_context, dropped, GetDropPosition(origin, direction));
            else
            {
                const std::optional<RaycastHit> hit = m_context.Session.GetScene().Raycast(origin, direction, m_context.Session.GetAssets());
                asset_drop::Give(m_context, dropped, hit ? hit->Entity : ConstEntity{});
            }
        });
    }

    void SceneViewportPanel::DrawTools(glm::vec2 position, glm::vec2 size)
    {
        const ui::FloatingBar bar({ position, position + size });
        bool first = true;

        const auto next = [&]
        {
            if (!first)
                bar.Gap();

            first = false;
        };

        const auto toolButton = [&](const char* icon, const char* name, const char* shortcut, ui::GizmoTool tool)
        {
            next();

            const ui::IdScope scope(name);
            if (ui::ToolButton(icon, m_tool == tool, ui::theme::Text))
                m_tool = tool;

            ui::Tooltip(std::format("{} ({})", name, shortcut));
        };

        toolButton(ui::icons::kMove, "Move", "W", ui::GizmoTool::Move);
        toolButton(ui::icons::kRotate, "Rotate", "E", ui::GizmoTool::Rotate);
        toolButton(ui::icons::kScale, "Scale", "R", ui::GizmoTool::Scale);

        next();
        ui::ToolDivider();

        next();
        const bool local = m_space == ui::GizmoSpace::Local;
        {
            const ui::IdScope scope("Space");
            if (ui::ToolButton(local ? ui::icons::kLocalSpace : ui::icons::kWorldSpace, false, ui::theme::Text))
                m_space = local ? ui::GizmoSpace::World : ui::GizmoSpace::Local;
        }

        ui::Tooltip(local ? "Local axes, click for world axes" : "World axes, click for local axes");

        const ConstEntity selected = m_context.Session.GetSelected();
        const ConstEntity looked = m_view.GetLookThrough(m_context.Session.GetScene());
        const bool looking = static_cast<bool>(looked);

        next();
        {
            const ui::Disabled disabled(!looking && !(selected && selected.Has<CameraComponent>()));

            const ui::IdScope scope("LookThrough");
            if (ui::ToolButton(ui::icons::kCamera, looking, ui::theme::Text))
            {
                if (looking)
                    m_view.StopLookingThrough();
                else
                    m_view.LookThrough(selected);
            }
        }

        if (looking)
            ui::Tooltip("Stop looking through " + EntityName(m_context.Session, looked));
        else
            ui::Tooltip("Look through the selected camera");
    }

    void SceneViewportPanel::DrawGizmo(glm::vec2 position, glm::vec2 size)
    {
        const ConstEntity entity = m_context.Session.GetSelected();
        if (!entity || entity.Has<InstancedComponent>())
            return;

        // The gizmo would be at the eye, and dragging it would move the view under the drag
        if (entity == m_view.GetLookThrough(m_context.Session.GetScene()))
            return;

        constexpr float translateSnap = 0.5f;
        constexpr float rotateSnap = 15.0f;
        constexpr float scaleSnap = 0.1f;

        const float snapValue = m_tool == ui::GizmoTool::Move ? translateSnap
            : m_tool == ui::GizmoTool::Rotate ? rotateSnap : scaleSnap;

        const KeyModifiers modifiers = ui::input::Modifiers();

        const Scene& scene = m_context.Session.GetScene();

        const CameraView view = m_view.GetView(scene);
        glm::mat4 world = entity.Get<WorldTransformComponent>().Matrix;

        m_context.GizmoInUse = ui::Gizmo(ui::Rect{ position, position + size }, view.View, view.Projection, world, ui::GizmoOptions{
            .Tool = m_tool,
            .Space = m_space,
            // Holding alt is for moving the camera
            .Enabled = !HasModifier(modifiers, KeyModifiers::Alt),
            .Snap = HasModifier(modifiers, KeyModifiers::Control) ? std::optional<float>(snapValue) : std::nullopt
        });

        if (m_context.GizmoInUse)
        {
            const char* step = m_tool == ui::GizmoTool::Move ? "Move" : m_tool == ui::GizmoTool::Rotate ? "Rotate" : "Scale";
            TransformComponent local = scene.ToLocal(entity, world);

            // Each frame of a drag takes the matrix apart, which rounds, and that would add up in a rotation that isn't changed
            const glm::quat before = entity.Get<TransformComponent>().Rotation;
            if (rotation_angles::Same(before, local.Rotation))
                local.Rotation = before;

            // After the frame, as the handles are drawn where the entity is now, and the scene is recorded after the UI
            m_context.Deferred.emplace_back([this, entity, local, step]
            {
                m_context.Session.GetSceneEditor().Edit<TransformComponent>(entity, [&](TransformComponent& c) { c = local; }, step);
            });
        }
    }
}
