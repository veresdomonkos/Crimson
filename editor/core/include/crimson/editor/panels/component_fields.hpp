#pragma once
#include <functional>
#include <string>
#include <vector>

#include <crimson/assets/asset_fields.hpp>
#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/reflection/hints.hpp>
#include <crimson/reflection/type_registry.hpp>

#include "crimson/editor/editor_context.hpp"

namespace crimson::editor
{
    // The icon a type registered, which can depend on the target's values, or its own where there is no target. Null for a type with none.
    [[nodiscard]] const char* TypeIcon(const TypeInfo& type, ConstAnyPtr target = {});

    // The row of a value in a props table
    struct DrawRow
    {
        std::string Label;
        ConstAnyPtr Reset;       // a value of the same type, which a reset goes back to
        const FieldHints& Hints; // of the field the value is in
        bool Unlabeled = false;  // for a text in a row that isn't a table
    };

    // A value's row, by its kind, and one for each element of a list or a map and each field of a struct. Returns
    // whether the value changed.
    bool DrawValue(EditorContext& context, MutAnyPtr value, const DrawRow& row);

    // A field's row and its tooltip. Nothing for a field that means nothing with the owner's other values. Returns
    // whether the value changed. The defaults are an object of the owner's type with its default values.
    bool DrawField(EditorContext& context, const FieldInfo& field, MutAnyPtr owner, ConstAnyPtr defaults, bool unlabeled = false);

    // The rows of an object's fields, in their order. drawOwn is asked at each one's place, draws what has its own way
    // there, or nothing where it is shown elsewhere, and says that it did. Returns the fields this changed.
    [[nodiscard]] std::vector<const FieldInfo*> DrawFields(EditorContext& context, MutAnyPtr owner, ConstAnyPtr defaults,
                                                           const std::function<bool(const FieldInfo&)>& drawOwn = {});

    struct AssetRowOptions
    {
        AssetID WhenEmpty;      // what an empty one stands for, which it shows
        AssetID Reset;          // what a reset puts back
        bool Resettable = true; // whether it offers to
        AssetID Imported;       // what an import made for it, which it calls "As imported"
    };

    // A row that picks an asset of the type. Returns true when another was picked.
    bool DrawAssetRow(EditorContext& context, const std::string& label, const TypeInfo& type, AssetID& id, const AssetRowOptions& options = {});

    // What a vector becomes when one of its axes was edited and the others follow: the axis that changed sets the ratio.
    // The edited one if none changed, or the one that changed was zero, as there is no ratio to keep then. A vector
    // scaled down to all zeros has lost its proportions, so it grows back with shape's, the last ones it had.
    [[nodiscard]] glm::vec3 ScaleUniformly(glm::vec3 previous, glm::vec3 edited, glm::vec3 shape);
}
