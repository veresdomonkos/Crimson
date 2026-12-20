#include "crimson/editor/panels/scene_viewport_panel.hpp"

#include <algorithm>
#include <filesystem>

#include <crimson/scene/component_types.hpp>
#include <crimson/scene/scene_instances.hpp>

#include <format>
#include <optional>

#include "crimson/editor/entity_commands.hpp"
#include "crimson/editor/inspector/type_plugin.hpp"
#include "crimson/editor/panels/asset_drag.hpp"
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

    // Whether dropping an asset of this type does anything: its plugin may do something of its own, others need a component
    // that makes an entity from them or takes them
    static bool CanDrop(const EditorContext& context, const TypeInfo& type)
    {
        const TypeRegistry& types = context.Session.GetTypes();

        if (context.Plugins.DropsInViewport(type, types) || FindSpawnField(types, type))
            return true;

        return std::ranges::any_of(Components(types), [&type](const TypeInfo& component)
        {
            return std::ranges::any_of(component.Fields, [&type](const FieldInfo& field)
            {
                const AssetDrop* drop = DropOf(field);
                return drop && drop->DropTarget && drop->Type == &type;
            });
        });
    }

    SceneViewportPanel::SceneViewportPanel(TextureHandle texture, float aspect, EditorContext& context, SceneView& view)
        : ViewportPanel({ .Title = "Scene", .Icon = ui::icons::kScene, .Slot = ui::DockSlot::Center, .Closable = false, .FillsWindow = true }, texture, aspect),
          m_context(context), m_view(view)
    {
        // While flying, the same keys move the camera
        const auto notFlying = [] { return !ui::input::MouseDown(MouseButton::Right); };

        AddCommand({ .Shortcuts = { { Key::W } }, .Enabled = notFlying, .Run = [this] { m_tool = ui::GizmoTool::Move; } });
        AddCommand({ .Shortcuts = { { Key::E } }, .Enabled = notFlying, .Run = [this] { m_tool = ui::GizmoTool::Rotate; } });
        AddCommand({ .Shortcuts = { { Key::R } }, .Enabled = notFlying, .Run = [this] { m_tool = ui::GizmoTool::Scale; } });

        // What is inside an instance can't be changed here
        AddCommand({ .Shortcuts = { { Key::Delete } },
                     .Enabled = [this, notFlying]
                     {
                         const Entity selected = m_context.Session.GetSelected();
                         return notFlying() && selected && !selected.Has<InstancedComponent>();
                     },
                     .Run = [this]
                     {
                         const Entity selected = m_context.Session.GetSelected();
                         m_context.Deferred.emplace_back([this, selected]
                         {
                             m_context.Session.GetScene().DestroyEntity(selected);
                             m_context.Session.GetHistory().Label("Delete");
                         });
                     } });

        // The same as the Hierarchy's, which has them in its menu. Pasting goes after the selection, like it does there.
        constexpr KeyModifiers kControl = KeyModifiers::Control;

        AddCommand({ .Shortcuts = { { Key::D, kControl } },
                     .Enabled = [this, notFlying] { return notFlying() && entity_commands::CanCopy(m_context.Session); },
                     .Run = [this] { m_context.Deferred.emplace_back([this] { entity_commands::Duplicate(m_context.Session); }); } });

        AddCommand({ .Shortcuts = { { Key::C, kControl } },
                     .Enabled = [this, notFlying] { return notFlying() && entity_commands::CanCopy(m_context.Session); },
                     .Run = [this]
                     {
                         const std::string text = entity_commands::Copy(m_context.Session);
                         if (!text.empty())
                             ui::input::SetClipboard(text);
                     } });

        AddCommand({ .Shortcuts = { { Key::V, kControl } },
                     .Enabled = [this, notFlying] { return notFlying() && entity_commands::CanPaste(m_context.Session); },
                     .Run = [this]
                     {
                         m_context.Deferred.emplace_back([this]
                         {
                             entity_commands::Paste(m_context.Session, ui::input::GetClipboard(), m_context.Session.GetSelected(), false);
                         });
                     } });

        AddCommand({ .Shortcuts = { { Key::V, kControl | KeyModifiers::Shift } },
                     .Enabled = [this, notFlying] { return notFlying() && entity_commands::CanPasteAsChild(m_context.Session); },
                     .Run = [this]
                     {
                         m_context.Deferred.emplace_back([this]
                         {
                             entity_commands::Paste(m_context.Session, ui::input::GetClipboard(), m_context.Session.GetSelected(), true);
                         });
                     } });
    }

    void SceneViewportPanel::OnImageDrawn(glm::vec2 position, glm::vec2 size)
    {
        HandleAssetDrop(position, size);

        // Left clicks focus a window by themselves, but flying starts with a right click
        if (IsHovered() && ui::input::MouseClicked(MouseButton::Right))
            Show();

        DrawGizmo(position, size);
        DrawToolbar(position);
        HandlePicking(position, size);
    }

    void SceneViewportPanel::HandlePicking(glm::vec2 position, glm::vec2 size)
    {
        if (!IsHovered() || !ui::input::MouseClicked(MouseButton::Left) || HasModifier(ui::input::Modifiers(), KeyModifiers::Alt))
            return;

        // These clicks belong to the toolbar and the gizmo. A viewport image doesn't count as a hovered item.
        if (ui::input::IsAnyItemHovered() || (m_context.Session.GetSelected() && ui::IsOverGizmo()))
            return;

        glm::vec3 origin;
        glm::vec3 direction;
        if (!GetRayUnderMouse(position, size, origin, direction))
            return;

        Scene& scene = m_context.Session.GetScene();
        Entity entity = scene.Raycast(origin, direction, m_context.Session.GetAssets());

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
        const TypeInfo* droppedType = nullptr;

        for (const TypeInfo& type : AssetTypes(m_context.Session.GetTypes()))
        {
            if (!CanDrop(m_context, type))
                continue;

            if (const AssetID id = asset_drag::AcceptOnLastItem(m_context.Session.GetAssets().Database(), type))
            {
                dropped = id;
                droppedType = &type;
            }
        }

        if (!dropped)
            return;

        glm::vec3 origin;
        glm::vec3 direction;
        if (!GetRayUnderMouse(position, size, origin, direction))
            return;

        m_context.Deferred.emplace_back([this, dropped, droppedType, origin, direction]
        {
            const AssetInfo* info = m_context.Session.GetAssets().Database().GetInfo(dropped);

            if (info && m_context.Plugins.DropsInViewport(*droppedType, m_context.Session.GetTypes()))
                m_context.Plugins.DropInViewport(*info, m_context, GetDropPosition(origin, direction));
            else if (const FieldInfo* spawn = FindSpawnField(m_context.Session.GetTypes(), *droppedType))
                CreateEntityFromAsset(*spawn, dropped, origin, direction);
            else
                AssignAssetToEntity(dropped, *droppedType, origin, direction);
        });
    }

    void SceneViewportPanel::CreateEntityFromAsset(const FieldInfo& spawn, AssetID asset, const glm::vec3& origin, const glm::vec3& direction)
    {
        const AssetInfo* info = m_context.Session.GetAssets().Database().GetInfo(asset);
        if (!info)
            return;

        const Entity entity = m_context.Session.GetScene().CreateEntity(std::filesystem::path(info->Path).stem().string());
        entity.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = GetDropPosition(origin, direction); });

        entity.Emplace(*spawn.Owner);
        AssignAsset(spawn, entity, asset, m_context.Session.GetAssets());

        m_context.Session.SelectEntity(entity);
        m_context.Session.GetHistory().Label("Create " + std::filesystem::path(info->Path).stem().string());
    }

    void SceneViewportPanel::AssignAssetToEntity(AssetID asset, const TypeInfo& type, const glm::vec3& origin, const glm::vec3& direction)
    {
        const Entity entity = m_context.Session.GetScene().Raycast(origin, direction, m_context.Session.GetAssets());
        if (!entity || entity.Has<InstancedComponent>())
            return;

        if (const FieldInfo* target = FindDropField(m_context.Session.GetTypes(), entity, type))
        {
            if (AssignAsset(*target, entity, asset, m_context.Session.GetAssets()))
                m_context.Session.GetHistory().Label("Assign " + target->Label);
        }
    }

    void SceneViewportPanel::DrawToolbar(glm::vec2 position)
    {
        const float margin = ui::theme::Scaled(ui::theme::SpaceS);

        ui::SetCursor(position + glm::vec2(margin));

        ui::Row row;

        const auto toolButton = [this](const char* icon, const char* name, const char* shortcut, ui::GizmoTool tool)
        {
            const ui::IdScope scope(name);
            if (ui::ToggleButton(icon, m_tool == tool))
                m_tool = tool;

            ui::Tooltip(std::format("{} ({})", name, shortcut));
        };

        toolButton(ui::icons::kMove, "Move", "W", ui::GizmoTool::Move);
        toolButton(ui::icons::kRotate, "Rotate", "E", ui::GizmoTool::Rotate);
        toolButton(ui::icons::kScale, "Scale", "R", ui::GizmoTool::Scale);

        const bool local = m_space == ui::GizmoSpace::Local;
        if (ui::Button(local ? ui::icons::kLocalSpace : ui::icons::kWorldSpace))
            m_space = local ? ui::GizmoSpace::World : ui::GizmoSpace::Local;

        ui::Tooltip(local ? "Local axes, click for world axes" : "World axes, click for local axes");

        const Entity selected = m_context.Session.GetSelected();
        const Entity looked = m_view.GetLookThrough();
        const bool looking = m_view.IsLookingThrough();

        {
            const ui::Disabled disabled(!looking && !(selected && selected.Has<CameraComponent>()));

            const ui::IdScope scope("LookThrough");
            if (ui::ToggleButton(ui::icons::kCamera, looking))
            {
                if (looking)
                    m_view.StopLookingThrough();
                else
                    m_view.LookThrough(selected);
            }
        }

        if (looking)
            ui::Tooltip("Stop looking through " + std::string(DisplayName(looked)));
        else
            ui::Tooltip("Look through the selected camera");
    }

    void SceneViewportPanel::DrawGizmo(glm::vec2 position, glm::vec2 size)
    {
        const Entity entity = m_context.Session.GetSelected();
        if (!entity || entity.Has<InstancedComponent>())
            return;

        // The gizmo would be at the eye, and dragging it would move the view under the drag
        if (entity == m_view.GetLookThrough())
            return;

        constexpr float translateSnap = 0.5f;
        constexpr float rotateSnap = 15.0f;
        constexpr float scaleSnap = 0.1f;

        const float snapValue = m_tool == ui::GizmoTool::Move ? translateSnap
            : m_tool == ui::GizmoTool::Rotate ? rotateSnap : scaleSnap;

        const KeyModifiers modifiers = ui::input::Modifiers();

        Scene& scene = m_context.Session.GetScene();

        const CameraView view = m_view.GetView(scene);
        glm::mat4 world = scene.ComputeWorldMatrix(entity);

        m_context.GizmoInUse = ui::Gizmo(ui::Rect{ position, position + size }, view.View, view.Projection, world, ui::GizmoOptions{
            .Tool = m_tool,
            .Space = m_space,
            // Holding alt is for moving the camera
            .Enabled = !HasModifier(modifiers, KeyModifiers::Alt),
            .Snap = HasModifier(modifiers, KeyModifiers::Control) ? std::optional<float>(snapValue) : std::nullopt
        });

        if (m_context.GizmoInUse)
        {
            const Entity parent = scene.GetEntity(entity.Get<RelationshipComponent>().Parent);

            // The gizmo moved the matrix, which is a write only if it ended up somewhere else
            const bool moved = PatchIfChanged(entity, TypeOf<TransformComponent>(), [&](MutAnyPtr component)
            {
                component.As<TransformComponent>().SetFromMatrix(glm::inverse(scene.ComputeWorldMatrix(parent)) * world);
            });

            if (moved)
                m_context.Session.GetHistory().Label(m_tool == ui::GizmoTool::Move ? "Move" : m_tool == ui::GizmoTool::Rotate ? "Rotate" : "Scale");
        }
    }
}
