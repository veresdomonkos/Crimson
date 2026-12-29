#include "crimson/editor/panels/scene_viewport_panel.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <vector>

#include "crimson/editor/gizmos/handles.hpp"
#include "crimson/editor/panels/asset_drag.hpp"
#include "crimson/editor/panels/asset_drop.hpp"
#include "crimson/editor/panels/entity_look.hpp"
#include "crimson/editor/rotation_angles.hpp"
#include "crimson/editor/ui/axis_widget.hpp"
#include "crimson/editor/ui/cards.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/gizmo.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/menus.hpp"
#include "crimson/editor/ui/painter.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    // In pixels at 100%, how close to what is clicked the mouse has to be
    constexpr float kIconRadius = 14.0f;
    constexpr float kOutlineRadius = 4.0f;
    constexpr float kHandleRadius = 9.0f;

    constexpr float kMoveSnap = 0.5f; // also what handles are dragged by

    constexpr const char* kGizmoMenu = "Gizmos";

    // Only an orthographic projection has a 1 there
    static bool IsOrthographic(const CameraView& view)
    {
        return view.Projection[3][3] == 1.0f;
    }

    // Where the mouse points on the ground, unless it points above the horizon
    static glm::vec3 GetDropPosition(const glm::vec3& origin, const glm::vec3& direction, bool orthographic)
    {
        constexpr float kDistanceWithoutGround = 5.0f;

        const float toGround = direction.y < -0.0001f ? -origin.y / direction.y : -1.0f;
        if (toGround > 0.0f)
            return origin + direction * toGround;

        // An orthographic view has no eye to be in front of, so there it is as deep in the view as the world's middle
        return origin + direction * (orthographic ? -glm::dot(origin, direction) : kDistanceWithoutGround);
    }

    SceneViewportPanel::SceneViewportPanel(ViewTarget& target, EditorContext& context, SceneView& view)
        : CameraViewPanel({ .Title = "Scene", .Icon = ui::icons::kScene, .Slot = ui::DockSlot::Center, .FillsWindow = true }, target),
          m_context(context), m_view(view), m_meshEdges(context.Session.GetAssets())
    {
        // While flying, the same keys move the camera
        const auto notFlying = [] { return !ui::input::MouseDown(MouseButton::Right); };

        AddCommand({ .Shortcuts = { { Key::W } }, .Enabled = notFlying, .Run = [this] { m_tool = SceneTool::Move; } });
        AddCommand({ .Shortcuts = { { Key::E } }, .Enabled = notFlying, .Run = [this] { m_tool = SceneTool::Rotate; } });
        AddCommand({ .Shortcuts = { { Key::R } }, .Enabled = notFlying, .Run = [this] { m_tool = SceneTool::Scale; } });
        AddCommand({ .Shortcuts = { { Key::T } }, .Enabled = notFlying, .Run = [this] { m_tool = SceneTool::EditShape; } });
    }

    void SceneViewportPanel::OnImageDrawn(glm::vec2 position, glm::vec2 size)
    {
        HandleAssetDrop(position, size);

        // Left clicks focus a window by themselves, but flying starts with a right click
        if (IsHovered() && ui::input::MouseClicked(MouseButton::Right))
            Show();

        // A drag of a handle ends with its tool
        if (m_tool != SceneTool::EditShape)
            m_handles = {};

        switch (m_tool)
        {
            case SceneTool::Move:      DrawGizmo(position, size, ui::GizmoTool::Move); break;
            case SceneTool::Rotate:    DrawGizmo(position, size, ui::GizmoTool::Rotate); break;
            case SceneTool::Scale:     DrawGizmo(position, size, ui::GizmoTool::Scale); break;
            case SceneTool::EditShape: EditWithHandles(position, size); break;
        }

        HandlePicking(position, size);
        DrawAxes(position, size);
        DrawTools(position, size);
    }

    GizmoScope SceneViewportPanel::Scope(float gameAspect) const
    {
        const Scene& scene = m_context.Session.GetScene();
        return { m_context.Session.GetSelected(), m_view.GetLookThrough(scene), gameAspect, m_view.GetView(scene) };
    }

    const GizmoList& SceneViewportPanel::CollectSceneGizmos(float gameAspect)
    {
        CollectGizmos(m_gizmoList, m_meshEdges, m_context.Session.GetScene(), GizmoTypes(m_context.Session.GetTypes(), m_context.Plugins),
                      m_gizmoSettings, Scope(gameAspect));
        return m_gizmoList;
    }

    void SceneViewportPanel::EditWithHandles(glm::vec2 position, glm::vec2 size)
    {
        const KeyModifiers modifiers = ui::input::Modifiers();
        const glm::vec2 mouse = ui::input::MousePosition();
        const glm::vec2 uv = (mouse - position) / size;

        HandleInput input{
            .ViewProj = m_view.GetView(m_context.Session.GetScene()).GetViewProj(),
            .Picture = { position, position + size },
            .Mouse = mouse,
            .Radius = ui::theme::Scaled(kHandleRadius),
            // Holding alt or the right button is for moving the camera, and what lies over the picture comes first
            .Hoverable = IsHovered() && uv.x >= 0.0f && uv.x <= 1.0f && uv.y >= 0.0f && uv.y <= 1.0f && !ui::input::IsAnyItemHovered()
                && !HasModifier(modifiers, KeyModifiers::Alt) && !ui::input::MouseDown(MouseButton::Right),
            .Pressed = ui::input::MouseClicked(MouseButton::Left),
            .Down = ui::input::MouseDown(MouseButton::Left),
            .Snap = HasModifier(modifiers, KeyModifiers::Control) ? std::optional<float>(kMoveSnap) : std::nullopt
        };
        GetMouseRay(position, size, input.RayOrigin, input.RayDirection);

        std::vector<HandleMark> marks;
        std::vector<GizmoEdit> edits = EditGizmos(m_handles, marks, GizmoTypes(m_context.Session.GetTypes(), m_context.Plugins),
                                                  m_gizmoSettings, Scope(1.0f), input);

        // A drag is one step, as the gizmo's is
        m_context.GizmoInUse = m_handles.IsDragging();

        for (GizmoEdit& edit : edits)
        {
            const ConstEntity entity = m_context.Session.GetSelected();

            m_context.Deferred.emplace_back([this, entity, type = edit.Type, value = std::move(edit.Component)]
            {
                m_context.Session.GetSceneEditor().Edit(entity, *type, [&](MutAnyPtr component) { type->Object.Assign(component, value.View()); },
                                                        std::format("Change {}", type->Name));
            });
        }

        const ui::ClipScope clip({ position, position + size });
        ui::Painter painter;

        for (const HandleMark& mark : marks)
            painter.Handle(mark.Position, mark.Color, mark.Hot);
    }

    void SceneViewportPanel::HandlePicking(glm::vec2 position, glm::vec2 size)
    {
        if (!IsHovered() || !ui::input::MouseClicked(MouseButton::Left) || HasModifier(ui::input::Modifiers(), KeyModifiers::Alt))
            return;

        // These clicks belong to the handles, the gizmo and what lies over the picture. A viewport image doesn't count as a
        // hovered item. A gizmo that stops being drawn mid-drag stays unfinished, so it is only asked while it is drawn.
        const bool overGizmo = m_tool != SceneTool::EditShape && m_context.Session.GetSelected() && ui::IsOverGizmo();
        if (ui::input::IsAnyItemHovered() || m_handles.IsHot() || overGizmo)
            return;

        glm::vec3 origin;
        glm::vec3 direction;
        if (!GetRayUnderMouse(position, size, origin, direction))
            return;

        const Scene& scene = m_context.Session.GetScene();
        const CameraView view = m_view.GetView(scene);
        const glm::mat4 viewProj = view.GetViewProj();
        const ui::Rect picture{ position, position + size };
        const glm::vec2 mouse = ui::input::MousePosition();

        // An icon first, also one behind a mesh, then an outline that no mesh hides, and then the mesh
        entt::entity picked = gizmo_picking::Icon(m_gizmoList, viewProj, picture, mouse, ui::theme::Scaled(kIconRadius));

        if (picked == entt::null)
        {
            const std::optional<RaycastHit> hit = scene.Raycast(origin, direction, m_context.Session.GetAssets());
            const std::optional<gizmo_picking::Outlined> outline =
                gizmo_picking::Outline(m_gizmoList, viewProj, picture, mouse, ui::theme::Scaled(kOutlineRadius));

            const float outlined = outline ? glm::dot(outline->Point - origin, direction) : 0.0f;

            // With some room, as an outline often lies right on its own mesh. It grows with what the view shows there: with
            // the distance, or with half the height of an orthographic one.
            const float room = 0.01f + 0.01f * (IsOrthographic(view) ? 1.0f / view.Projection[1][1] : outlined);
            if (outline && !(hit && hit->Distance < outlined - room))
                picked = outline->Entity;
            else if (hit)
                picked = hit->Entity.GetRaw();
        }

        ConstEntity entity = picked == entt::null ? ConstEntity{} : scene.GetEntity(picked);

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

        GetMouseRay(position, size, origin, direction);
        return true;
    }

    void SceneViewportPanel::GetMouseRay(glm::vec2 position, glm::vec2 size, glm::vec3& origin, glm::vec3& direction) const
    {
        const glm::vec2 uv = (ui::input::MousePosition() - position) / size;
        const CameraView view = m_view.GetView(m_context.Session.GetScene());
        const glm::mat4 clipToWorld = glm::inverse(view.GetViewProj());

        // The panel shows the image flipped, so the top of it is the top of clip space
        const glm::vec2 ndc(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
        const glm::vec4 nearPoint = clipToWorld * glm::vec4(ndc, 0.0f, 1.0f);
        const glm::vec4 farPoint = clipToWorld * glm::vec4(ndc, 1.0f, 1.0f);

        origin = glm::vec3(nearPoint) / nearPoint.w;
        direction = glm::normalize(glm::vec3(farPoint) / farPoint.w - origin);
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

        const bool orthographic = IsOrthographic(m_view.GetView(m_context.Session.GetScene()));

        m_context.Deferred.emplace_back([this, dropped, origin, direction, orthographic]
        {
            const AssetInfo* info = m_context.Session.GetAssets().Database().GetInfo(dropped);
            if (!info)
                return;

            if (asset_drop::MakesEntity(m_context, *info->Type))
                asset_drop::MakeAt(m_context, dropped, GetDropPosition(origin, direction, orthographic));
            else
            {
                const std::optional<RaycastHit> hit = m_context.Session.GetScene().Raycast(origin, direction, m_context.Session.GetAssets());
                asset_drop::Give(m_context, dropped, hit ? hit->Entity : ConstEntity{});
            }
        });
    }

    void SceneViewportPanel::DrawAxes(glm::vec2 position, glm::vec2 size)
    {
        const Scene& scene = m_context.Session.GetScene();

        // A camera that is looked through is part of the scene, and holding alt is for moving the editor's
        const bool enabled = !m_view.GetLookThrough(scene) && !HasModifier(ui::input::Modifiers(), KeyModifiers::Alt);

        const ui::ClipScope clip({ position, position + size });
        const ui::Rect picture{ position, position + size };
        const CameraView view = m_view.GetView(scene);

        const bool orthographic = IsOrthographic(view);

        const ui::AxisClick click = ui::AxisWidget(picture, view.View, orthographic, enabled);
        if (click.End)
            m_viewSide = click.End;

        const bool caption = ui::AxisCaption(picture, orthographic ? "Ortho" : "Persp", enabled);
        if (click.Cube || caption)
            m_toggleProjection = true;

        if (enabled)
            ui::Tooltip(orthographic ? "Orthographic, click for perspective" : "Perspective, click for orthographic");
    }

    void SceneViewportPanel::DrawTools(glm::vec2 position, glm::vec2 size)
    {
        // Asked here, where it is opened from
        const bool menuOpen = ui::Popup::IsOpen(kGizmoMenu);

        std::optional<ui::FloatingBar> bar(std::in_place, ui::Rect{ position, position + size });
        bool first = true;

        const auto next = [&]
        {
            if (!first)
                bar->Gap();

            first = false;
        };

        const auto toolButton = [&](const char* icon, const char* name, const char* shortcut, SceneTool tool)
        {
            next();

            const ui::IdScope scope(name);
            if (ui::ToolButton(icon, m_tool == tool, ui::theme::Text))
                m_tool = tool;

            ui::Tooltip(std::format("{} ({})", name, shortcut));
        };

        toolButton(ui::icons::kMove, "Move", "W", SceneTool::Move);
        toolButton(ui::icons::kRotate, "Rotate", "E", SceneTool::Rotate);
        toolButton(ui::icons::kScale, "Scale", "R", SceneTool::Scale);
        toolButton(ui::icons::kEditShape, "Edit shape", "T", SceneTool::EditShape);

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

        next();
        ui::ToolDivider();

        next();
        const bool open = ui::ToolTextButton("Gizmos", menuOpen);
        const ui::Rect button = ui::item::Bounds();

        // Opened and drawn in the panel's window, not the bar's
        bar.reset();

        if (open)
            ui::Popup::Open(kGizmoMenu);

        DrawGizmoMenu({ button.Min.x, button.Max.y + ui::theme::Scaled(ui::theme::SpaceXS) });
    }

    void SceneViewportPanel::DrawGizmoMenu(glm::vec2 at)
    {
        const ui::Popup popup(kGizmoMenu, { .Position = at });
        if (!popup)
            return;

        ui::Checkbox("Show gizmos", m_gizmoSettings.Show);
        ui::Separator();

        const ui::Disabled disabled(!m_gizmoSettings.Show);
        const std::vector<GizmoType> types = GizmoTypes(m_context.Session.GetTypes(), m_context.Plugins);
        constexpr std::array<std::string_view, 3> shapes = { "Off", "Selected", "All" };

        float nameWidth = 0.0f;
        for (const GizmoType& type : types)
            nameWidth = std::max(nameWidth, ui::ButtonWidth(type.Type->Name));

        const float left = ui::Cursor().x;
        const float iconColumn = left + nameWidth + ui::theme::Scaled(ui::theme::SpaceM);
        const float shapeColumn = iconColumn + ui::theme::Scaled(44.0f);

        const float header = ui::Cursor().y;
        ui::SetCursor({ iconColumn, header });
        ui::Text("Icon", ui::TextStyle::Muted);
        ui::SetCursor({ shapeColumn, header });
        ui::Text("Shape", ui::TextStyle::Muted);

        for (const GizmoType& type : types)
        {
            const ui::IdScope scope(type.Type->Id);
            const float row = ui::Cursor().y;
            const float textRow = row + ui::FramePadding().y;
            const GizmoSettings::Type before = m_gizmoSettings.Of(type.Type->Id);
            GizmoSettings::Type shown = before;

            ui::SetCursor({ left, textRow });
            ui::Text(type.Type->Name);

            if (type.Plugin->HasIcon())
            {
                ui::SetCursor({ iconColumn, row });
                ui::Checkbox("##Icon", shown.Icon);
            }
            else
            {
                ui::SetCursor({ iconColumn, textRow });
                ui::Text("\xE2\x80\x93", ui::TextStyle::Muted);
            }

            ui::SetCursor({ shapeColumn, row });
            int chosen = static_cast<int>(shown.Shapes);
            if (ui::SegmentedControl("Shapes", shapes, chosen))
                shown.Shapes = static_cast<GizmoShapes>(chosen);

            if (shown != before)
                m_gizmoSettings.Types[type.Type->Id] = shown;
        }
    }

    void SceneViewportPanel::DrawGizmo(glm::vec2 position, glm::vec2 size, ui::GizmoTool tool)
    {
        const ConstEntity entity = m_context.Session.GetSelected();
        if (!entity || entity.Has<InstancedComponent>())
            return;

        // The gizmo would be at the eye, and dragging it would move the view under the drag
        if (entity == m_view.GetLookThrough(m_context.Session.GetScene()))
            return;

        constexpr float rotateSnap = 15.0f;
        constexpr float scaleSnap = 0.1f;

        const float snapValue = tool == ui::GizmoTool::Move ? kMoveSnap
            : tool == ui::GizmoTool::Rotate ? rotateSnap : scaleSnap;

        const KeyModifiers modifiers = ui::input::Modifiers();

        const Scene& scene = m_context.Session.GetScene();

        const CameraView view = m_view.GetView(scene);
        glm::mat4 world = entity.Get<WorldTransformComponent>().Matrix;

        const bool dragged = ui::Gizmo(ui::Rect{ position, position + size }, view.View, view.Projection, world, ui::GizmoOptions{
            .Tool = tool,
            .Space = m_space,
            // Holding alt is for moving the camera
            .Enabled = !HasModifier(modifiers, KeyModifiers::Alt),
            .Snap = HasModifier(modifiers, KeyModifiers::Control) ? std::optional<float>(snapValue) : std::nullopt
        });

        m_context.GizmoInUse = dragged;

        if (dragged)
        {
            const char* step = tool == ui::GizmoTool::Move ? "Move" : tool == ui::GizmoTool::Rotate ? "Rotate" : "Scale";
            TransformComponent local = scene.ToLocal(entity, world);

            // Each frame of a drag takes the matrix apart, which rounds, and that would add up in a rotation that isn't changed
            const auto& before = entity.Get<TransformComponent>();
            if (rotation_angles::Same(before.Rotation, local.Rotation))
                local.Rotation = before.Rotation;

            local.Position = Dragged(before.Position, local.Position);
            local.Scale = Dragged(before.Scale, local.Scale);

            // After the frame, as the handles are drawn where the entity is now, and the scene is recorded after the UI
            m_context.Deferred.emplace_back([this, entity, local, step]
            {
                m_context.Session.GetSceneEditor().Edit<TransformComponent>(entity, [&](TransformComponent& c) { c = local; }, step);
            });
        }
    }
}
