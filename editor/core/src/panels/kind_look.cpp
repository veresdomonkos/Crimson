#include "crimson/editor/panels/kind_look.hpp"

#include <utility>

#include <crimson/scene/component_types.hpp>
#include <crimson/scene/components.hpp>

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
        if (entity.Has<ColliderComponent>() || entity.Has<RigidBodyComponent>())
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
}
