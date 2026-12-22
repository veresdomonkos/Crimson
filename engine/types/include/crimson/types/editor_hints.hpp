#pragma once
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include <glm/glm.hpp>

#include "crimson/types/type_info.hpp"

namespace crimson
{
    // What the editor shows of a field besides its value
    struct FieldEditorHints
    {
        std::string Label;   // like "Inner Cone"
        std::string Tooltip; // shown after its row in the Inspector, if there is one

        // Whether it means anything with the target's other values, like a light's range with a directional one. Always when
        // not set.
        std::function<bool(ConstAnyPtr target)> VisibleIf;

        // Whether it offers to reset to its default. Off for one that is no good empty, like a material's shader.
        bool Resettable = true;
    };

    // What the editor shows of a type
    struct TypeEditorHints
    {
        // The Lucide name of its icon, which can depend on its values. An empty target asks for the type's own, and null is none.
        std::function<std::string_view(ConstAnyPtr target)> Icon;
        std::optional<glm::vec3> Color; // in sRGB
    };

    // The hints of a field or a type, which are the defaults for one that was given none
    [[nodiscard]] inline const FieldEditorHints& EditorHintsOf(const FieldInfo& field)
    {
        static const FieldEditorHints kNone;
        const FieldEditorHints* hints = field.Facets.Find<FieldEditorHints>();
        return hints ? *hints : kNone;
    }

    [[nodiscard]] inline const TypeEditorHints& EditorHintsOf(const TypeInfo& type)
    {
        static const TypeEditorHints kNone;
        const TypeEditorHints* hints = type.Facets.Find<TypeEditorHints>();
        return hints ? *hints : kNone;
    }
}
