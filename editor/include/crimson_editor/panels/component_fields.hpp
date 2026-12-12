#pragma once
#include <functional>
#include <string>
#include <string_view>

#include <crimson/asset_manager/asset_manager.hpp>
#include <crimson/asset_manager/field_traits.hpp>
#include <crimson/scene/component_registry.hpp>

#include "crimson_editor/editor_context.hpp"

namespace crimson::editor
{
    // The icon a type registered, which can depend on the component's values. Null for a type with none.
    [[nodiscard]] const char* ComponentIcon(const ComponentType& type, const void* component);

    // The widgets a field's value is drawn with, as a row of a props table each. Every field is drawn through them, by what
    // its value is: a field only says which widget it needs, and these are the one place that is drawn.
    [[nodiscard]] FieldWidgets MakeFieldWidgets(EditorContext& context);

    // A field's row in a props table, by its type, with its default to reset to, then its tooltip. Returns true when the
    // value changed. The object is the struct the field is of.
    bool DrawField(const FieldInfo& field, void* object, const FieldWidgets& widgets);

    // What a vector becomes when one of its axes was edited and the others follow: the axis that changed sets the ratio.
    // The edited one if none changed, or the one that changed was zero, as there is no ratio to keep then. A vector
    // scaled down to all zeros has lost its proportions, so it grows back with shape's, the last ones it had.
    [[nodiscard]] glm::vec3 ScaleUniformly(glm::vec3 previous, glm::vec3 edited, glm::vec3 shape);

    // The fields of the entity's component that mean something with its values, each followed by what the editor does
    // after it was given a value (AssignField). Returns true when any changed.
    bool DrawComponentFields(const ComponentType& type, Entity entity, EditorContext& context);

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
