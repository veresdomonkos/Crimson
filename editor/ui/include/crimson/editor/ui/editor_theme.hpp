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
        inline constexpr Color PopupBackground = FromRgb(0x26272b);

        // Every line, one pixel wide
        inline constexpr Color Border = FromRgb(0x303136);

        inline constexpr Color Text         = FromRgb(0xdcdcdf);
        inline constexpr Color TextMuted    = FromRgb(0x989aa1);
        inline constexpr Color TextOnAccent = FromRgb(0xffffff);

        inline constexpr Color Warning = FromRgb(0xffbf57);
        inline constexpr Color Error   = FromRgb(0xff8a5c);
        inline constexpr Color Success = FromRgb(0x7fb488);

        // Muted and of similar lightness, so no kind of asset shouts over the others
        inline constexpr Color Folder    = FromRgb(0xb39a68);
        inline constexpr Color FolderTab = FromRgb(0x998459);

        // What the icon of something is drawn in, by its kind
        inline constexpr Color KindScene    = FromRgb(0x7ba3cc);
        inline constexpr Color KindMaterial = FromRgb(0xe0935a);
        inline constexpr Color KindEmpty    = FromRgb(0x8f9096); // also of an icon that says no kind
        inline constexpr Color KindMesh    = FromRgb(0xa5a6ac);
        inline constexpr Color KindLight   = FromRgb(0xd8bc6a);
        inline constexpr Color KindCamera  = FromRgb(0xb094cf);
        inline constexpr Color KindPhysics = FromRgb(0x7fb488);

        // The frame around the window while the game runs. The soft blue of a scene's icon, as the accent is only for selection and focus.
        inline constexpr Color Playing = KindScene;

        // The letters and stripes of X, Y, Z and W fields
        inline constexpr Color AxisX = FromRgb(0xe57982);
        inline constexpr Color AxisY = FromRgb(0x7fb065);
        inline constexpr Color AxisZ = FromRgb(0x6d95dc);
        inline constexpr Color AxisW = { 0.45f, 0.45f, 0.48f, 1.00f };

        // Behind images, where nothing is drawn yet
        inline constexpr Color Backdrop = FromRgb(0x0b0b0c);

        // What an asset is drawn in when its type has no color of its own, which a type registers (TypeInfo::Color)
        inline constexpr Color AssetOther    = { 0.42f, 0.43f, 0.46f, 1.00f };

        // The spacing scale, and the one border size
        inline constexpr float SpaceXS = 4.0f;
        inline constexpr float SpaceS  = 8.0f;
        inline constexpr float SpaceM  = 12.0f;
        inline constexpr float SpaceL  = 16.0f;
        inline constexpr float SpaceXL = 24.0f;

        inline constexpr float BorderSize = 1.0f;

        // The type scale, in two weights. Icons are drawn at the body size.
        inline constexpr float FontBody    = 14.0f;
        inline constexpr float FontSmall   = 12.0f;
        inline constexpr float FontHeading = 16.0f;
        inline constexpr float IconSize    = FontBody;

        // A size from the scales above at the monitor's scale, for what the style does not scale by itself
        [[nodiscard]] float Scaled(float size);
    }
}
