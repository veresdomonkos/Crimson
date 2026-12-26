#pragma once
#include <crimson/scene/entity.hpp>

#include "crimson/editor/ui/types.hpp"

namespace crimson::editor
{
    // What an entity is taken to be, the first of these that it is: a light on a mesh is a light
    enum class EntityKind
    {
        Scene, // a placed scene, and the root, which is the open one
        Camera,
        Light,
        Mesh,
        Physics, // a collider or a body with nothing above
        Empty
    };

    struct KindLook
    {
        const char* Icon;
        ui::Color Color;
    };

    [[nodiscard]] EntityKind KindOf(ConstEntity entity);

    // The icon and the color that say the kind, the same everywhere in the editor
    [[nodiscard]] KindLook LookOf(EntityKind kind);

    // What a component's icon is drawn in: the color of the kind it makes an entity, grey for another of the engine's, and
    // that of text for one of a game's
    [[nodiscard]] ui::Color ComponentColor(const TypeInfo& component);

    // The icon it goes by where components are listed, without a value of it to go by
    [[nodiscard]] const char* ComponentIcon(const TypeInfo& component);
}
