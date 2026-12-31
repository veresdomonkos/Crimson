#include "crimson/editor/panels/kind_look.hpp"

#include <utility>

#include <crimson/physics/physics_components.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/reflection/any_value.hpp>

#include "crimson/editor/panels/component_fields.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"

namespace crimson::editor
{
    EntityKind KindOf(ConstEntity entity)
    {
        if (entity.Has<SceneInstanceComponent>() || entity == entity.GetEntities()->GetRoot())
            return EntityKind::Scene;
        if (entity.Has<CameraComponent>())
            return EntityKind::Camera;
        if (entity.Has<LightComponent>())
            return EntityKind::Light;
        if (entity.Has<MeshRendererComponent>())
            return EntityKind::Mesh;
        if (entity.Has<ColliderComponent>() || entity.Has<TriggerComponent>() || entity.Has<RigidBodyComponent>())
            return EntityKind::Physics;

        return EntityKind::Empty;
    }

    KindLook LookOf(EntityKind kind)
    {
        switch (kind)
        {
            case EntityKind::Scene: return { ui::icons::kScene, ui::theme::KindScene };
            case EntityKind::Camera: return { ui::icons::kCamera, ui::theme::KindCamera };
            case EntityKind::Light: return { ui::icons::kDirectionalLight, ui::theme::KindLight };
            case EntityKind::Mesh: return { ui::icons::kMesh, ui::theme::KindMesh };
            case EntityKind::Physics: return { ui::icons::kCollider, ui::theme::KindPhysics };
            case EntityKind::Empty: return { ui::icons::kEntity, ui::theme::KindEmpty };
        }

        std::unreachable();
    }

    const char* ComponentIcon(const TypeInfo& component)
    {
        // A light's own depends on which light it is, so it goes by its kind's
        if (&component == &TypeOf<LightComponent>())
            return LookOf(EntityKind::Light).Icon;

        // Another's can depend on its values too, so it is the one of a new one
        const AnyValue fresh = AnyValue::New(component);
        const char* const icon = TypeIcon(component, fresh.View());
        return icon ? icon : ui::icons::kScript;
    }

    ui::Color ComponentColor(const TypeInfo& component)
    {
        if (&component == &TypeOf<CameraComponent>())
            return LookOf(EntityKind::Camera).Color;
        if (&component == &TypeOf<LightComponent>())
            return LookOf(EntityKind::Light).Color;
        if (&component == &TypeOf<MeshRendererComponent>())
            return LookOf(EntityKind::Mesh).Color;
        if (&component == &TypeOf<ColliderComponent>() || &component == &TypeOf<TriggerComponent>() || &component == &TypeOf<RigidBodyComponent>())
            return LookOf(EntityKind::Physics).Color;
        if (&component == &TypeOf<TransformComponent>())
            return ui::theme::KindEmpty;

        return ui::theme::Text;
    }
}
