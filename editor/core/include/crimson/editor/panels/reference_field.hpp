#pragma once
#include <string>
#include <string_view>

#include <crimson/renderer/resource_handles.hpp>

#include "crimson/editor/ui/types.hpp"

namespace crimson::editor
{
    // What the frame of a reference shows
    struct ReferenceLook
    {
        const char* Icon = nullptr;
        ui::Color IconColor;
        TextureHandle Picture; // in place of the icon, if there is one
        std::string Text;
        std::string Context; // muted after the text
        std::string Tooltip; // of the name, if any
        bool Missing = false;
        bool Picking = false; // its picker is open
    };

    // The frame of a field that names something, such as an asset or an entity: an icon, a name, and a button at the right end
    // that opens a picker. It knows nothing of what is named, so the field makes it, then asks for drops on it, and draws it.
    // Drawn disabled it is greyed and can't be changed, but its name can still be clicked, which only shows what it names.
    class ReferenceFrame
    {
    public:
        // Makes the item, which stays the last one until Draw. In a row of ui::props, right-clicking it offers the reset.
        explicit ReferenceFrame(std::string_view id);

        // The field's own id, by which the picker knows it
        [[nodiscard]] ui::WidgetId Owner() const { return m_owner; }

        [[nodiscard]] const ui::Rect& Bounds() const { return m_bounds; }
        [[nodiscard]] bool NameClicked() const { return m_clicked; }

        // Where a picker opens
        [[nodiscard]] glm::vec2 Below() const { return { m_bounds.Min.x, m_bounds.Max.y }; }

        // Returns whether the button was clicked
        [[nodiscard]] bool Draw(const ReferenceLook& look) const;
    private:
        ui::WidgetId m_owner;
        ui::Rect m_bounds;
        float m_nameRight = 0.0f; // where the name ends and the button starts
        bool m_hovered = false;   // the name, and not the button
        bool m_clicked = false;
    };
}
