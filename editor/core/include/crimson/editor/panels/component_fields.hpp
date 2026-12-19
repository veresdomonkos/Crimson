#pragma once
#include <functional>
#include <string>
#include <string_view>

#include <crimson/assets/asset_fields.hpp>
#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/entity_fields.hpp>
#include <crimson/types/field_traits.hpp>
#include <crimson/types/type_registry.hpp>

#include "crimson/editor/editor_context.hpp"

namespace crimson::editor
{
    // The icon a type registered, which can depend on the target's values, or its own where there is no target. Null for a type with none.
    [[nodiscard]] const char* TypeIcon(const TypeInfo& type, ConstAnyPtr target = {});

    // The widgets a field's value is drawn with, as a row of a props table each. Every field is drawn through them, by what
    // its value is: a field only says which widget it needs, and these are the one place that is drawn. The owner is the
    // asset whose import settings are drawn, if they are (AssetFieldWidgets::Owner). Unlabeled ones are for a row that isn't a table.
    [[nodiscard]] FieldWidgets MakeFieldWidgets(EditorContext& context, AssetID owner = {}, bool unlabeled = false);

    // A field's row in a props table, by its type, with its default to reset to, then its tooltip. Returns true when the
    // value changed. The target is the struct the field is of.
    bool DrawField(const FieldInfo& field, MutAnyPtr target, const FieldWidgets& widgets);

    // What a vector becomes when one of its axes was edited and the others follow: the axis that changed sets the ratio.
    // The edited one if none changed, or the one that changed was zero, as there is no ratio to keep then. A vector
    // scaled down to all zeros has lost its proportions, so it grows back with shape's, the last ones it had.
    [[nodiscard]] glm::vec3 ScaleUniformly(glm::vec3 previous, glm::vec3 edited, glm::vec3 shape);

    // What a row that picks an entity says
    struct EntityFieldText
    {
        std::string None;    // for none, in the list and when nothing is chosen
        std::string Unset;   // shown while nothing is chosen
        std::string Missing; // shown while what was chosen isn't there or isn't accepted
    };

    // A row that picks one of the open scene's entities, not counting those inside instances, which can't be referenced.
    // Only the ones that are accepted are in the list. Returns true when another was chosen.
    bool EntityField(std::string_view label, EditorContext& context, EntityID& id, const EntityFieldText& text, const std::function<bool(Entity)>& accepts);
}
