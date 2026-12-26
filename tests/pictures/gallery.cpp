#include "pictures/gallery.hpp"

#include <format>
#include <string>

#include <crimson/editor/ui/editor_theme.hpp>
#include <crimson/editor/ui/icons.hpp>
#include <crimson/editor/ui/layout.hpp>
#include <crimson/editor/ui/painter.hpp>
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

    // A tree as the Hierarchy has one, then the lists of the other panels
    static void DrawTree()
    {
        const ui::TreeRow root("demo", { .Icon = ui::icons::kScene, .Label = "demo", .DefaultOpen = true });
        if (!root.IsOpen())
            return;

        const auto leaf = [](const char* name, const char* icon, bool selected = false, bool muted = false)
        {
            const ui::TreeRow row(name, { .Icon = icon, .Label = name, .Selected = selected, .Leaf = true, .Muted = muted });
        };

        leaf("Floor", ui::icons::kMesh);
        leaf("Bunny", ui::icons::kMesh, true);
        leaf("Camera", ui::icons::kCamera);
        leaf("Switched off", ui::icons::kMesh, false, true);
        leaf("A name that is far too long for the column it is in", ui::icons::kMesh);

        const ui::TreeRow lights("Lights", { .Icon = ui::icons::kFolder, .Label = "Lights" });
    }

    void DrawRows()
    {
        const ui::WindowScope window("Gallery", ui::WindowKind::Fullscreen);

        {
            const ui::Region column("##Column", glm::vec2(270.0f, 520.0f));
            DrawTree();
            ui::Spacing();

            ui::ListRow("Game", { .Text = "Game" });
            ui::ListRow("Input", { .Text = "Input", .Selected = true });
            ui::ListRow("Physics", { .Text = "Physics" });
            ui::Spacing();

            ui::ListRow("Saved", { .Icon = ui::icons::kInfo, .Before = "14:03:40", .Text = "Saved demo.scene" });
            ui::ListRow("Imported", { .Icon = ui::icons::kInfo, .Before = "14:03:58", .Text = "Imported meshes/house.glb", .Count = 3 });
            ui::ListRow("Warned", { .Icon = ui::icons::kWarning, .IconColor = theme::Warning, .Before = "14:04:11",
                                    .Text = "Texture bricks has no mip levels", .TextColor = theme::Warning });
            ui::ListRow("Failed", { .Icon = ui::icons::kError, .IconColor = theme::Error, .Before = "14:05:02",
                                    .Text = "Shader S_Water does not compile", .TextColor = theme::Error, .Selected = true });
            ui::Spacing();

            ui::ListRow("Project", { .Text = "Demo", .Detail = "C:/Projects/Demo" });
            ui::ListRow("Source", { .Icon = ui::icons::kMesh, .Text = "SM_Cube", .After = "Engine" });
        }

        ui::SetCursor(glm::vec2(300.0f, 8.0f));
        const ui::TileGrid grid(98.0f);

        const auto tile = [](const char* name, bool selected)
        {
            const ui::TileLayout layout = ui::Tile(name, 98.0f, selected);
            ui::Painter painter;
            painter.Icon(layout.Icon, ui::icons::kFolder, theme::Folder);
            painter.ClippedText(layout.LabelPosition, layout.LabelWidth, name, layout.LabelColor);
        };

        tile("materials", false);
        tile("props", false);
        tile("scenes", true);
    }

    void DrawControls()
    {
        const ui::WindowScope window("Gallery", ui::WindowKind::Fullscreen);

        {
            const ui::Row buttons;
            static_cast<void>(ui::Button("Button"));
            static_cast<void>(ui::ToggleButton("Group", true));
            {
                const ui::Disabled disabled(true);
                static_cast<void>(ui::Button("Disabled"));
            }
            static_cast<void>(ui::PrimaryButton("Save All"));
            static_cast<void>(ui::SmallButton("Assets"));
        }
        ui::Spacing();

        {
            const ui::Row tools;
            static_cast<void>(ui::ToolButton(ui::icons::kMove, true));
            static_cast<void>(ui::ToolButton(ui::icons::kRotate));
            static_cast<void>(ui::ToolButton(ui::icons::kScale));
            const ui::Disabled disabled(true);
            static_cast<void>(ui::ToolButton(ui::icons::kStop));
        }
        ui::Spacing();

        static bool s_on = true;
        static bool s_off = false;
        ui::Checkbox("Cast Shadows", s_on);
        ui::Checkbox("Use Gravity", s_off);
        {
            const ui::Disabled disabled(true);
            ui::Checkbox("Is Trigger", s_on);
        }
        ui::Spacing();

        static std::string s_name = "Bunny";
        static std::string s_empty;
        static ui::SearchFilter s_filter;
        ui::NextItemWidth(240.0f);
        ui::InputText("##Name", s_name);
        ui::NextItemWidth(240.0f);
        ui::InputText("##Empty", s_empty, { .Hint = "Name" });
        ui::NextItemWidth(240.0f);
        ui::SearchBox("##Search", s_filter, "Search");

        ui::NextItemWidth(240.0f);
        if (const ui::Combo combo("##Shape", "Box"); combo)
        {
            for (const char* shape : { "Box", "Sphere", "Capsule" })
                ui::ListRow(shape, { .Text = shape, .Selected = std::string_view(shape) == "Box" });
        }
    }
}
