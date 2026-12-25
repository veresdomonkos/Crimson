#pragma once
#include "crimson/editor/ui/editor_theme.hpp"

// Every measured size, state color and duration of the editor's look, which only the UI layer names. Measured from the
// approved mockup in a browser, in pixels at 100%. What a panel may name is in editor_theme.hpp.
namespace crimson::editor::ui::look
{
    using theme::FromRgb;

    // Icons that don't say a kind
    inline constexpr Color Icon = FromRgb(0x8f9096);

    // Around popups, and behind a tooltip
    inline constexpr Color PopupBorder       = FromRgb(0x45464c);
    inline constexpr Color TooltipBackground = FromRgb(0x0f1012);

    // The frame of what has the keyboard, and of what is dragged
    inline constexpr Color Focus = FromRgb(0xd8405a);

    // The one filled button of a dialog, darker than the accent, which its white text needs
    inline constexpr Color MainButton      = FromRgb(0xb8304a);
    inline constexpr Color MainButtonHover = FromRgb(0xcb3b56);

    inline constexpr Color CheckBorder = FromRgb(0x6c6d75);
    inline constexpr Color Tick        = FromRgb(0xee5a70);
    inline constexpr Color SplitterHover = FromRgb(0x5a5b63);

    // Heights of the parts of the window
    inline constexpr float TopLineHeight    = 40.0f;
    inline constexpr float TabHeadHeight    = 32.0f;
    inline constexpr float ToolbarHeight    = 36.0f;
    inline constexpr float StatusLineHeight = 26.0f;

    // A panel's tabs: where the first starts, and the gap to the next
    inline constexpr float TabInset = 12.0f;
    inline constexpr float TabGap   = 18.0f;

    // The sides of the default layout, and the least each can be dragged to
    inline constexpr float LeftWidth     = 270.0f;
    inline constexpr float RightWidth    = 370.0f;
    inline constexpr float BottomHeight  = 290.0f;
    inline constexpr float MinLeftWidth  = 170.0f;
    inline constexpr float MinRightWidth = 250.0f;
    inline constexpr float MinBottom     = 150.0f;

    // Rows and fields
    inline constexpr float TreeRowHeight       = 24.0f;
    inline constexpr float TreeIndent          = 18.0f;
    inline constexpr float RowIconGap          = 7.0f;
    inline constexpr float FieldHeight         = 26.0f;
    inline constexpr float SearchHeight        = 28.0f;
    inline constexpr float ButtonHeight        = 30.0f;
    inline constexpr float AddButtonHeight     = 34.0f;
    inline constexpr float PropertyRowHeight   = 32.0f;
    inline constexpr float LabelColumnWidth    = 118.0f;
    inline constexpr float PropertyIndent      = 23.0f;
    inline constexpr float SectionHeaderHeight = 30.0f;
    inline constexpr float CheckboxSize        = 16.0f;
    inline constexpr float ToolWidth           = 32.0f;
    inline constexpr float ToolHeight          = 26.0f;

    // The least anything that can be clicked is, also where its picture is smaller
    inline constexpr float MinClickSize = 24.0f;

    inline constexpr float ScrollbarWidth = 8.0f;

    // Popups, menus and dialogs. Every other corner has theme::Radius.
    inline constexpr float PopupRadius  = 7.0f;
    inline constexpr float DialogRadius = 8.0f;
    inline constexpr float PopupPadding = 5.0f;
    inline constexpr float MenuLineHeight = 28.0f;

    // How much of its color is left of what can't be used
    inline constexpr float DisabledAlpha = 0.4f;

    // Seconds
    inline constexpr float HoverFade        = 0.10f;
    inline constexpr float PopupFade        = 0.15f;
    inline constexpr float NotificationFade = 0.25f;
}
