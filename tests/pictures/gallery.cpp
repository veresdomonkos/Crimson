#include "pictures/gallery.hpp"

#include <format>
#include <string>

#include <crimson/editor/ui/editor_theme.hpp>
#include <crimson/editor/ui/icons.hpp>
#include <crimson/editor/ui/layout.hpp>
#include <crimson/editor/ui/widgets.hpp>
#include <crimson/editor/ui/window.hpp>

namespace crimson::pictures::gallery
{
    namespace ui = editor::ui;
    namespace theme = editor::ui::theme;

    void DrawText()
    {
        const ui::WindowScope window("Gallery", ui::WindowKind::Fullscreen);

        {
            const ui::FontScope heading(ui::Font::Bold, theme::FontHeading);
            ui::Text("Page title, 16 bold: Project Settings");
        }

        ui::Text("Body text, 14: Hamburgefons jumps over the lazy dog, ÁÉŐŰ gjpqy");
        {
            const ui::BoldScope bold;
            ui::Text("Section heading, 14 bold: Mesh Renderer");
        }
        ui::Text("Muted text, 14: Position, Rotation, Cast Shadows", ui::TextStyle::Muted);
        {
            const ui::FontScope small(theme::FontSmall);
            ui::Text("Secondary text, 12: 8 assets, Saved demo.scene, Vulkan", ui::TextStyle::Muted);
        }

        ui::Spacing();
        ui::Text("0123456789  digits of one width");
        ui::Text("1111111111");
        ui::Text("8888888888");

        ui::Spacing();
        ui::Text(std::format("{}  A warning", ui::icons::kWarning), theme::Warning);
        ui::Text(std::format("{}  An error", ui::icons::kError), theme::Error);
        ui::Text("Success", theme::Success);
        ui::Text(std::format("{}  Search   {}  Play   {}  Folder   {}  Picker", ui::icons::kSearch, ui::icons::kPlay, ui::icons::kFolder,
            ui::icons::kPicker));

        ui::Separator();

        static std::string s_name = "Bunny";
        static bool s_on = true;
        static bool s_off = false;

        ui::NextItemWidth(300.0f);
        ui::InputText("##Name", s_name);
        ui::NextItemWidth(300.0f);
        if (const ui::Combo combo("##Shape", "Box"); combo)
            ui::Text("Box");

        ui::Checkbox("On##On", s_on);
        ui::Checkbox("Off##Off", s_off);

        // Pressing one does nothing, as there is nothing behind it
        const ui::Row buttons;
        static_cast<void>(ui::Button("Button"));
        static_cast<void>(ui::PrimaryButton("Main"));
        {
            const ui::Disabled disabled(true);
            static_cast<void>(ui::Button("Disabled"));
        }
    }
}
