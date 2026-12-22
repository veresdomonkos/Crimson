#pragma once
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <glm/glm.hpp>

#include "crimson/types/type_info.hpp"

namespace crimson
{
    // How the editor shows a field and its value. What a list or a map holds is shown by the hints of its field.
    struct FieldHints
    {
        // For a number, or each of a vector's: what it can be, and how fast it changes when dragged
        std::optional<std::pair<float, float>> Range;
        float Speed = 0.01f;

        bool Uniform = false; // offers to change a vector along all axes together, like a scale

        std::string Label;   // like "Inner Cone"
        std::string Tooltip; // shown after its row in the Inspector, if there is one

        // Whether it means anything with the target's other values, like a light's range with a directional one. Always when
        // not set.
        std::function<bool(ConstAnyPtr target)> VisibleIf;

        bool Resettable = true; // offers to reset to its default. Off for one that is no good empty, like a material's shader.
        bool Hidden = false;    // has no row of its own, as something else draws it, like a material's plugin its values
    };

    // What the editor shows of a type
    struct TypeEditorHints
    {
        // The Lucide name of its icon, which can depend on its values. An empty target asks for the type's own, and null is none.
        std::function<std::string_view(ConstAnyPtr target)> Icon;
        std::optional<glm::vec3> Color; // in sRGB
    };

    // The hints of a field or a type, which are the defaults for one that was given none
    [[nodiscard]] inline const FieldHints& EditorHintsOf(const FieldInfo& field) { return field.Facets.GetOrDefault<FieldHints>(); }
    [[nodiscard]] inline const TypeEditorHints& EditorHintsOf(const TypeInfo& type) { return type.Facets.GetOrDefault<TypeEditorHints>(); }
}
