#pragma once
#include "crimson/editor/ui/types.hpp"

namespace crimson::editor::ui
{
    // The two weights of the editor's font
    enum class Font
    {
        Regular,
        Bold
    };

    // The editor's colors and sizes, in one place so the panels agree. Colors are in sRGB, sizes are in pixels at 100%.
    // docs/architecture/editor-ui.md has the rules for using them.
    namespace theme
    {
        // An opaque color from its sRGB bytes, as a design tool and the mockup write it
        [[nodiscard]] constexpr Color FromRgb(unsigned rgb)
        {
            const auto channel = [rgb](int shift) { return static_cast<float>((rgb >> shift) & 0xFFu) / 255.0f; };
            return { channel(16), channel(8), channel(0), 1.0f };
        }

        // Surfaces, from the back to the front. They share one slight cool tint, so they read as one family of greys.
        inline constexpr Color AppBackground   = FromRgb(0x17181b);
        inline constexpr Color PanelBackground = FromRgb(0x1f2023);
        inline constexpr Color FrameBackground = FromRgb(0x292a2e);
        inline constexpr Color PopupBackground = FromRgb(0x26272b);

        // What the pointer does to a surface is told with a lighter grey, never with the accent. A field, which is lighter
        // than a panel at rest, has a lighter one.
        inline constexpr Color Hover      = FromRgb(0x2b2c30);
        inline constexpr Color FieldHover = FromRgb(0x34353b);
        inline constexpr Color Pressed    = FromRgb(0x3a3b41);

        // Every line, one pixel wide
        inline constexpr Color Border = FromRgb(0x303136);

        inline constexpr Color Text         = FromRgb(0xdcdcdf);
        inline constexpr Color TextMuted    = FromRgb(0x989aa1);
        inline constexpr Color TextOnAccent = FromRgb(0xffffff);

        // The one accent. It marks selection, focus, the active tab's line and primary buttons, and nothing else.
        inline constexpr Color Accent        = FromRgb(0xc9364a);
        inline constexpr Color Selection     = FromRgb(0x4a2027);
        inline constexpr Color TextSelection = { Accent.R, Accent.G, Accent.B, 0.35f };

        inline constexpr Color Warning = FromRgb(0xffbf57);
        inline constexpr Color Error   = FromRgb(0xff8a5c);
        inline constexpr Color Success = FromRgb(0x7fb488);

        // The frame around the window while the game runs. A blue, as the accent is only for selection and focus.
        inline constexpr Color Playing = { 0.25f, 0.55f, 0.95f, 1.00f };

        // Controls tinted with a status color are drawn at these alphas, without and with the pointer over them
        inline constexpr float TintAlpha      = 0.25f;
        inline constexpr float TintHoverAlpha = 0.40f;

        // Muted and of similar lightness, so no kind of asset shouts over the others
        inline constexpr Color Folder    = FromRgb(0xb39a68);
        inline constexpr Color FolderTab = FromRgb(0x998459);

        // The letters and stripes of X, Y, Z and W fields
        inline constexpr Color AxisX = FromRgb(0xe57982);
        inline constexpr Color AxisY = FromRgb(0x7fb065);
        inline constexpr Color AxisZ = FromRgb(0x6d95dc);
        inline constexpr Color AxisW = { 0.45f, 0.45f, 0.48f, 1.00f };

        // Behind images, where nothing is drawn yet
        inline constexpr Color Backdrop = FromRgb(0x0b0b0c);

        // What an asset is drawn in when its type has no color of its own, which a type registers (TypeInfo::Color)
        inline constexpr Color AssetOther    = { 0.42f, 0.43f, 0.46f, 1.00f };

        // A row of the Inspector the pointer is over, and the tint behind the entries of an open list. Both are a faint white over
        // what is behind them, so a list inside a list is one step stronger.
        inline constexpr Color RowHover = { 1.00f, 1.00f, 1.00f, 0.05f };
        inline constexpr Color ListTint = { 1.00f, 1.00f, 1.00f, 0.025f };

        // The spacing scale, and the one corner radius and border size
        inline constexpr float SpaceXS = 4.0f;
        inline constexpr float SpaceS  = 8.0f;
        inline constexpr float SpaceM  = 12.0f;
        inline constexpr float SpaceL  = 16.0f;
        inline constexpr float SpaceXL = 24.0f;

        inline constexpr float Radius         = 4.0f;
        inline constexpr float BorderSize     = 1.0f;
        inline constexpr float AccentLineSize = 2.0f;

        // How far the band of a row and the tint of a list reach out past the row's arrow column and its right end, the same for both
        inline constexpr float RowInset = SpaceXS;

        // The type scale, in two weights. Icons are drawn at the body size.
        inline constexpr float FontBody    = 14.0f;
        inline constexpr float FontSmall   = 12.0f;
        inline constexpr float FontHeading = 16.0f;
        inline constexpr float IconSize    = FontBody;

        // A size from the scales above at the monitor's scale, for what the style does not scale by itself
        [[nodiscard]] float Scaled(float size);
    }
}
