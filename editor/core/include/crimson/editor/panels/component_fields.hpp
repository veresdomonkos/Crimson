#pragma once
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <crimson/assets/asset_fields.hpp>
#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/entity_fields.hpp>
#include <crimson/types/type_registry.hpp>

#include "crimson/editor/editor_context.hpp"

namespace crimson::editor
{
    // The icon a type registered, which can depend on the target's values, or its own where there is no target. Null for a type with none.
    [[nodiscard]] const char* TypeIcon(const TypeInfo& type, ConstAnyPtr target = {});

    // How the fields of one object are drawn
    struct FieldDrawOptions
    {
        AssetID ImportOwner;    // the asset whose import settings are drawn, if they are, whose sub-assets its fields name
        bool Unlabeled = false; // for a row that isn't a table
    };

    // A field's row in a props table, by what its value's type is, with its default to reset to, then its tooltip. Nothing for
    // a field that means nothing with the target's other values. Returns true when the value changed. The target is the struct
    // the field is of, and the defaults are one made with its default values.
    bool DrawField(EditorContext& context, const FieldInfo& field, MutAnyPtr target, ConstAnyPtr defaults, const FieldDrawOptions& options = {});

    // The fields of an object that are visible, each a row, or what the plugin of its type draws for them. Returns the ones that
    // changed.
    [[nodiscard]] std::vector<const FieldInfo*> DrawFields(EditorContext& context, MutAnyPtr owner, ConstAnyPtr defaults, const FieldDrawOptions& options = {});

    struct AssetRowOptions
    {
        AssetID WhenEmpty;      // what an empty one stands for, which it shows
        AssetID Reset;          // what a reset puts back
        bool Resettable = true; // whether it offers to
        AssetID Within;         // the asset whose fields it is in, whose sub-assets it names without their source
    };

    // A row that picks an asset of the type. Returns true when another was picked.
    bool DrawAssetRow(EditorContext& context, const std::string& label, const TypeInfo& type, AssetID& id, const AssetRowOptions& options = {});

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
