#pragma once
#include <crimson/reflection/type_info.hpp>

#include "crimson/editor/ui/property_fields.hpp"

namespace crimson::editor
{
    // Does to the list what was asked of it in the Inspector. The elements are moved by what their type says copies and
    // assigns one, and an index past the end changes nothing.
    void ApplyListEdit(const ListAccess& list, MutAnyPtr value, const ui::props::ListEdit& edit);
}
