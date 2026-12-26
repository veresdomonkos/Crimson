#pragma once
#include <crimson/assets/asset_types.hpp>

#include "crimson/editor/ui/types.hpp"

namespace crimson
{
    class TypeRegistry;
}

namespace crimson::editor
{
    // What tells the kinds of assets apart: the color they are drawn in, and their icon, which their types registered
    [[nodiscard]] ui::Color AssetColor(const TypeRegistry& types, const TypeInfo* type);
    [[nodiscard]] const char* AssetIcon(const TypeRegistry& types, const TypeInfo* type);
}
