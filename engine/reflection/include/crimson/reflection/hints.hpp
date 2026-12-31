#pragma once
#ifdef CRIMSON_EDITOR
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <glm/glm.hpp>

#include "crimson/reflection/any_ptr.hpp"

// Only in a build with the editor. The builders take hints in every build, and leave them out in one without it.

namespace crimson
{
    // How the editor shows a field, and what can be dropped on it. What a list or a map holds is shown by the hints of its field.
    struct FieldHints
    {
        std::string Label;   // like "Inner Cone", made from the key unless it is given
        std::string Tooltip; // shown after its row in the Inspector, if there is one

        std::optional<std::pair<float, float>> Range; // what an int, a float or each number of a vec4 can be. A vec3 has none.
        float Speed = 0.01f;                          // how fast a number, or each of a vector's, changes when dragged

        bool Uniform = false;   // offers to change a vector along all axes together, like a scale
        bool Resettable = true; // offers to reset to its default. Off for one that is no good empty, like a material's shader.
        bool Inline = false;    // a struct's fields are shown among its owner's, without a section of their own

        // Whether it means anything with the target's other values, like a light's range with a directional one. Always when
        // not set.
        std::function<bool(ConstAnyPtr target)> VisibleIf;

        // For a component's field that holds an asset. A dropped one makes an entity with the component, like a mesh, or is
        // set on it, in a list on the first entry.
        bool SpawnsFrom = false;
        bool DropTarget = false;
    };

    // How the editor shows a type
    struct TypeHints
    {
        // The Lucide name of its icon, which can depend on its values. An empty target asks for the type's own, and not set
        // is none.
        std::function<std::string_view(ConstAnyPtr target)> Icon;
        std::optional<glm::vec3> Color; // in sRGB
        std::string Description;        // what it does, shown where a component is picked to be added
    };
}
#endif
