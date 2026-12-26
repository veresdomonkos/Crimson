#pragma once
#include <vector>

#include "crimson/editor/editor_context.hpp"
#include "crimson/editor/panels/picker_window.hpp"

namespace crimson::editor::asset_picker
{
    // What the picker lists for assets: None first, then the project's assets, then the engine's, each by name without regard
    // to case, then by source. Internal ones are left out.
    [[nodiscard]] std::vector<PickerEntry> Entries(const TypeRegistry& types, std::vector<const AssetInfo*> assets);

    // For a field of assets of the type, with their thumbnails in the grid. The context has to outlive it, as it does the
    // window it has.
    [[nodiscard]] PickerContent Content(EditorContext& context, const TypeInfo& type, AssetID imported = {});
}
