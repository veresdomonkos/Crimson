#pragma once
#include <string>
#include <vector>

#include <crimson/scene/entity.hpp>
#include <crimson/reflection/type_info.hpp>

#include "crimson/editor/editor_context.hpp"
#include "crimson/editor/ui/types.hpp"

namespace crimson::editor
{
    // Add Component: the button at the end of an entity's components, and the popup it opens with a search over every
    // component that can be added, the engine's own and the project's. Those the entity has are listed but can't be picked.
    class AddComponentMenu
    {
    public:
        // What is picked is added between frames, as adding a component can move the others, which this frame's panels still
        // point to
        void Draw(EditorContext& context, ConstEntity entity);
    private:
        void DrawList(EditorContext& context, ConstEntity entity, ui::Rect anchor);

        std::string m_search;
        const TypeInfo* m_highlighted = nullptr; // what Enter adds
    };
}
