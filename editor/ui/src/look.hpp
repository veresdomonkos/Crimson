#pragma once
#include "crimson/editor/ui/editor_theme.hpp"

// Every measured size, state color and duration of the editor's look, which only the UI layer names. Measured from the
// approved mockup in a browser, in pixels at 100%. What a panel may name is in editor_theme.hpp.
namespace crimson::editor::ui::look
{
    using theme::FromRgb;

    // The surfaces of fields, check boxes and buttons at rest
    inline constexpr Color FrameBackground = FromRgb(0x292a2e);

    // What the pointer does to a surface is told with a lighter grey, never with the accent. A field, which is lighter than
    // a panel at rest, has a lighter one.
    inline constexpr Color Hover      = FromRgb(0x2b2c30);
    inline constexpr Color FieldHover = FromRgb(0x34353b);
    inline constexpr Color Pressed    = FromRgb(0x3a3b41);
    inline constexpr Color PartHover        = FromRgb(0x36373d); // a tile on the band of an asset's parts
    inline constexpr Color FieldButtonHover = FromRgb(0x3d3e44); // a button inside a field, on its hover

    // Muted text on what is lit, where the muted color would be too faint to read
    inline constexpr Color MutedOnLit = FromRgb(0xabadb4);

    // The one accent. It marks selection, focus, the active tab's line and primary buttons, and nothing else.
    inline constexpr Color Accent        = FromRgb(0xc9364a);
    inline constexpr Color Selection     = FromRgb(0x4a2027);
    inline constexpr Color TextSelection = { Accent.R, Accent.G, Accent.B, 0.35f };

    inline constexpr float AccentLineSize = 2.0f;

    // The line around a panel that floats, and what stands between the buttons at the right of its head
    inline constexpr Color FloatingBorder = FromRgb(0x4a4b52);
    inline constexpr float HeadButtonGap  = 2.0f;
    inline constexpr float TabBarStart    = 6.5f; // of the first tab, as ImGui places it

    // How much of the accent is over what was pointed at, at first
    inline constexpr float PingAlpha = 0.4f;

    // Corners. Rows have none.
    inline constexpr float Radius     = 4.0f;
    inline constexpr float ToolRadius = 3.0f;

    // Inside a row: from its edge to what is in it, the column of a tree's arrow and of an icon, and a picture in a row
    inline constexpr float RowPadding      = 8.0f;
    inline constexpr float RowPartWidth    = 16.0f;
    inline constexpr float RowPictureSize  = 22.0f;
    inline constexpr float DetailRowHeight = 44.0f;
    inline constexpr float MenuIconGap     = 9.0f;

    // Left and right of a button's text
    inline constexpr float ButtonPadding      = 14.0f;
    inline constexpr float SmallButtonPadding = 8.0f;
    inline constexpr float TogglePadding      = 11.0f; // of a toggle that says how many there are

    // Icons that don't say a kind
    inline constexpr Color Icon = theme::KindEmpty;

    // The row that what is dragged is held onto, stronger than a selected one, which it may be
    inline constexpr Color DropInto = FromRgb(0x6b2f39);

    // What is left of a row while it is dragged, and of the label at the pointer where it can't be dropped
    inline constexpr float DraggedAlpha = 0.4f;
    inline constexpr float RefusedAlpha = 0.45f;

    // The label at the pointer, from the pointer and inside
    inline constexpr Color DragLabelBackground = { 0.149f, 0.153f, 0.169f, 0.9f };
    inline constexpr Color DragLabelText = FromRgb(0xc4c5ca);
    inline constexpr float DragLabelRight = 16.0f;
    inline constexpr float DragLabelDown = 8.0f;
    inline constexpr float DragLabelPaddingX = 8.0f;
    inline constexpr float DragLabelGap = 6.0f;
    inline constexpr float DragLabelHeight = 20.0f;

    // How near the edge a list starts to scroll while something is dragged over it
    inline constexpr float ScrollEdge = 24.0f;
    inline constexpr float ScrollSpeed = 360.0f; // pixels a second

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
    inline constexpr float StatusLineHeight = 26.0f;

    // A panel's tabs. The first name starts twice the padding in, and the names are twice the padding, the spacing and one
    // pixel ImGui adds apart, which makes the mockup's 12 and 18.
    inline constexpr float TabPadding = 5.5f;
    inline constexpr float TabSpacing = 6.0f;

    // The sides of the default layout. A height here has no line in it, which the mockup's has.
    inline constexpr float LeftWidth    = 270.0f;
    inline constexpr float RightWidth   = 370.0f;
    inline constexpr float BottomHeight = 289.0f;

    // The least a docked panel can be, by where it belongs: any one, the right side, and the middle, which keeps the room for
    // the Scene
    inline constexpr float MinPanelWidth   = 170.0f;
    inline constexpr float MinPanelHeight  = 149.0f;
    inline constexpr float MinRightWidth   = 250.0f;
    inline constexpr float MinCenterWidth  = 418.0f;
    inline constexpr float MinCenterHeight = 178.0f;

    // What of a splitter lights up, though its line is one pixel
    inline constexpr float SplitterGrab = 5.0f;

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

    // The Inspector's rows: how narrow the label column and the values can be dragged, the panels that are too narrow for
    // vectors beside their labels and for a slider beside its field, and a label that is above its value
    inline constexpr float LeastLabelWidth   = 70.0f;
    inline constexpr float LeastValueRoom    = 150.0f;
    inline constexpr float StackedPanelWidth = 340.0f;
    inline constexpr float SlimPanelWidth    = 290.0f;
    inline constexpr float StackedLabelAbove = 5.0f;
    inline constexpr float StackedLabelBelow = 4.0f;
    inline constexpr float StackedLabelLine  = 18.0f;

    // A list: how far a list inside one is moved in, and where its arrow and the line under it are, left of its name
    inline constexpr float ListIndent        = 14.0f;
    inline constexpr float ListArrowFromName = 11.0f; // to the middle of the arrow
    inline constexpr float ListToggleBefore  = 24.0f; // what opens and closes it starts this far left of the name
    inline constexpr float ListToggleAfter   = 6.0f;  // and ends this far right of it
    inline constexpr Color ListLine          = Pressed;
    inline constexpr float ListLineEnd       = 5.0f; // above the last entry's bottom

    // An entry of a list, from where the list's name starts: the grip, the number, and at the right the column of the x
    inline constexpr float ListGripCenter     = 16.0f;
    inline constexpr float ListNumberStart    = 32.0f;
    inline constexpr float ListNarrowNumber   = 18.0f; // the number's column where the panel is too narrow for the label column
    inline constexpr float ListRemoveColumn   = 26.0f;
    inline constexpr float ListGripAlpha      = 0.55f; // until the pointer is on its row
    inline constexpr float ListInsertStart    = 12.0f; // of the line where a dragged entry would go
    inline constexpr float ListInsertPast     = 4.0f;  // past the right edge of the rows
    inline constexpr float ListEmptyHeight    = 33.0f;

    // A number that is cut off: how far before its field's edge, and over what length it fades
    inline constexpr float NumberEdge = 4.0f;
    inline constexpr float NumberFade = 14.0f;

    // Inside a vector's field
    inline constexpr float VectorPadding   = 7.0f;
    inline constexpr float VectorLetterGap = 5.0f;
    inline constexpr float VectorTypedInset = 2.0f; // of the text being typed in its own box, which keeps what scrolls off the letter

    inline constexpr Color BubbleBorder = FromRgb(0x505158);

    // A slider and the number field beside it
    inline constexpr float SliderFieldWidth = 62.0f;
    inline constexpr float SliderGap        = 12.0f;
    inline constexpr float SliderTrackSize  = 4.0f;
    inline constexpr float SliderKnobSize   = 10.0f;
    inline constexpr Color SliderFill       = FromRgb(0x77787f);
    inline constexpr Color SliderRest       = FromRgb(0x34353a);
    inline constexpr Color SliderKnob       = FromRgb(0xb9bac0);

    // Over an asset's fields: its picture, and what is around it
    inline constexpr float HeadingPicture = 38.0f;
    inline constexpr float HeadingAbove   = 2.0f;
    inline constexpr float HeadingIcon    = 34.0f;
    inline constexpr float HeadingGap     = 10.0f;
    inline constexpr float HeadingDetail  = 3.0f; // between the name and what it is
    inline constexpr float HeadingBelow   = 10.0f;

    // A reference's field: its picture, and the button that picks
    inline constexpr float ReferenceStart       = 5.0f;
    inline constexpr float ReferencePicture     = 18.0f;
    inline constexpr float ReferenceGap         = 7.0f;
    inline constexpr float ReferenceButtonWidth = 28.0f;
    inline constexpr Color ReferenceButtonIcon  = FromRgb(0x7d7e86);

    // A section's header: what is above it and under its rows, and between its arrow, icon and name
    inline constexpr float SectionAbove = 6.0f;
    inline constexpr float SectionBelow = 10.0f;
    inline constexpr float SectionGap   = 7.0f;
    inline constexpr float ToolWidth           = 32.0f;
    inline constexpr float ToolHeight          = 26.0f;

    // The group of play buttons, and the status line's text and counts
    inline constexpr float ToolGroupPadding = 2.0f;
    inline constexpr float ToolGap          = 2.0f;
    inline constexpr float StatusPadding    = 14.0f;
    inline constexpr float StatusGap        = 43.0f; // from the message to the counts
    inline constexpr float StatusCountPadding = 7.0f;

    // A menu: its least width, the parts of a line, and the line between two groups
    inline constexpr float MenuMinWidth       = 210.0f;
    inline constexpr float MenuLinePadding    = 9.0f;
    inline constexpr float MenuLineGap        = 9.0f;
    inline constexpr float MenuIconWidth      = 16.0f;
    inline constexpr float MenuTickWidth      = 14.0f;
    inline constexpr float MenuShortcutGap    = 33.0f; // at the least, from the label
    inline constexpr float MenuSeparatorSpace = 5.0f; // above and below the line
    inline constexpr float MenuSeparatorInset = 4.0f;
    inline constexpr float SubmenuOverlap     = 4.0f;
    inline constexpr float StatusIconGap    = 5.0f; // from an icon to its number
    inline constexpr float StatusCountGap   = 11.0f; // from a number to the next icon
    inline constexpr float StatusCountHeight  = 17.0f;
    inline constexpr float StatusIconSize     = 13.0f;

    // The top line: the logo, where the first menu starts, and the menus' names in it
    inline constexpr float LogoSize        = 22.0f;
    inline constexpr float TopLinePadding  = 14.0f;
    inline constexpr float MenuBarStart    = 48.0f;
    inline constexpr float MenuBarPadding  = 8.0f;
    inline constexpr float MenuBarHeight   = 26.0f; // of a name's background
    inline constexpr float MenuBarGap      = 4.0f;

    // The logo's five faces, from the top right one around
    inline constexpr Color HeroLight = FromRgb(0x3a151e); // behind the logo of a project without a picture
    inline constexpr Color Logo[] = { FromRgb(0xf0637a), FromRgb(0xe04a62), FromRgb(0xc9364f), FromRgb(0xab2a43), FromRgb(0x8f2039) };

    // The least anything that can be clicked is, also where its picture is smaller
    inline constexpr float MinClickSize = 24.0f;

    // Of the outline around the window that Ctrl+Tab goes to
    inline constexpr float WindowingHighlightAlpha = 0.7f;

    inline constexpr float ScrollbarWidth = 8.0f;

    // The popup with a search, such as a picker, and its list
    inline constexpr Color SearchBackground        = FromRgb(0x1b1c1f);
    inline constexpr Color PopupLine               = FromRgb(0x35363c);
    inline constexpr Color PopupShadowLayer        = { 0.0f, 0.0f, 0.0f, 0.096f }; // together two thirds black
    inline constexpr int   PopupShadowLayers       = 11;
    inline constexpr float PopupShadowSpread       = 22.0f;
    inline constexpr float PopupShadowOffset       = 14.0f;
    inline constexpr Color BlankPicture            = FromRgb(0x66676e); // the dashed circle of an entry that stands for nothing
    inline constexpr float SearchPopupGap          = 4.0f;  // to what opened it
    inline constexpr float SearchPopupScreenMargin = 8.0f;
    inline constexpr float SearchBarPadding        = 8.0f;
    inline constexpr float SearchButtonGap         = 4.0f;  // between its buttons, and between tiles
    inline constexpr float SearchListLeast         = 120.0f;
    inline constexpr float SearchListPadding       = 4.0f;
    inline constexpr float SearchGridPadding       = 6.0f;
    inline constexpr float SearchLineHeight        = 32.0f;
    inline constexpr float SearchLinePadding       = 8.0f;
    inline constexpr float SearchLineGap           = 9.0f;
    inline constexpr float SearchDisabledAlpha     = 0.45f;
    inline constexpr float SearchHeadingAbove      = 9.0f;
    inline constexpr float SearchHeadingBelow      = 4.0f;
    inline constexpr float SearchSeparatorAbove    = 4.0f;
    inline constexpr float SearchSeparatorInset    = 6.0f;
    inline constexpr float SearchNoteSpace         = 16.0f;
    inline constexpr float SearchTileHeight        = 86.0f;
    inline constexpr float SearchTileAbove         = 10.0f;
    inline constexpr float SearchTilePicture       = 46.0f;
    inline constexpr float SearchTileIcon          = 34.0f;
    inline constexpr float SearchTileGap           = 7.0f;
    inline constexpr float SearchTileInset         = 3.0f;
    inline constexpr float SearchFooterPaddingX    = 12.0f;
    inline constexpr float SearchFooterPaddingY    = 7.0f;

    // A tile: a square this much larger than its picture, with up to two lines of name under it. A part of a source is
    // smaller, and its highlight is inside its tile.
    inline constexpr float TileExtra        = 48.0f;
    inline constexpr float TileAbove        = 11.0f;
    inline constexpr float TilePadding      = 5.0f;
    inline constexpr float TileNameGap      = 5.0f;
    inline constexpr float TileNameLine     = 15.0f;
    inline constexpr float TileIconScale    = 0.92f; // of the picture's room
    inline constexpr float TileGapX         = 8.0f;
    inline constexpr float TileGapY         = 14.0f;
    inline constexpr float TileGridPaddingX = 12.0f;
    inline constexpr float TileGridPaddingY = 10.0f;
    inline constexpr float PartScale        = 0.74f; // of its picture
    inline constexpr float PartAbove        = 14.0f;
    inline constexpr float PartInset        = 4.0f;
    inline constexpr float PartBandRadius   = 6.0f;
    inline constexpr float TileArrowSize    = 24.0f;
    inline constexpr float TileArrowRight   = 2.0f;
    inline constexpr Color SourceTile       = FromRgb(0x2e2f34);
    inline constexpr Color PartBand         = FromRgb(0x26272b);
    inline constexpr Color PartOutline      = FromRgb(0x3f4047);
    inline constexpr Color TileArrowHover   = FromRgb(0x4a4b52);

    // The line across a panel that holds what acts on it, the one at its bottom, and the path in the first
    inline constexpr float ToolbarPadding   = 8.0f;
    inline constexpr float SearchWidth      = 240.0f;
    inline constexpr float ToolbarGap       = 10.0f;
    inline constexpr float FooterHeight     = 26.0f;
    inline constexpr float FooterPadding    = 12.0f;
    inline constexpr float FooterSliderWidth = 110.0f;
    inline constexpr float CrumbGap         = 8.0f;

    // The bar that floats over a view, and what is in it: a tool with a name, and the line that parts two groups
    inline constexpr Color FloatingBarBackground = { 0.090f, 0.094f, 0.106f, 0.88f };
    inline constexpr float FloatingBarInset      = 8.0f; // from the picture's corner
    inline constexpr float FloatingBarPadding    = 3.0f;
    inline constexpr float ToolTextPadding   = 10.0f;
    inline constexpr float ToolDividerHeight = 18.0f;
    inline constexpr float ToolDividerSpace  = 5.0f;

    // The axes in the corner of the Scene view, from their center to the middle of an end, and the circles there
    inline constexpr float AxisLength        = 36.0f;
    inline constexpr float AxisEndRadius     = 10.0f;
    inline constexpr float AxisLineSize      = 2.0f;
    inline constexpr float AxisCubeSize      = 14.0f;
    inline constexpr float AxisNegativeShade = 0.35f; // of the axis' color
    inline constexpr float AxisCaptionGap    = 4.0f;  // from the lowest an end can be to the text under them

    // The colors of Blender's axes, about a third of the way to grey, to stay calm beside the scene
    inline constexpr Color AxisEndX = FromRgb(0xbb374b);
    inline constexpr Color AxisEndY = FromRgb(0x70a415);
    inline constexpr Color AxisEndZ = FromRgb(0x2f73bb);
    inline constexpr Color AxisCube = FromRgb(0xb8b9bf);

    // A card of numbers in the corner of a view
    inline constexpr float CardWidth         = 176.0f;
    inline constexpr float CardPaddingX      = 12.0f;
    inline constexpr float CardPaddingY      = 9.0f;
    inline constexpr float CardLine          = 21.0f;
    inline constexpr float CardHeadline      = 20.0f; // the one text that is not of the type scale
    inline constexpr float CardHeadlineLine  = 26.0f;
    inline constexpr float CardHeadlineBelow = 6.0f;
    inline constexpr float CardFoldGap       = 4.0f;
    inline constexpr Color CardBackground    = { 0.090f, 0.094f, 0.106f, 0.7f };
    inline constexpr Color CardMuted         = FromRgb(0xb4b6bd); // lighter than muted text, as the picture shows through

    // A notification, and where the newest is from the corner
    inline constexpr float NotificationWidth        = 330.0f;
    inline constexpr float NotificationInset        = 14.0f;
    inline constexpr float NotificationBetween      = 8.0f;
    inline constexpr float NotificationPaddingLeft  = 12.0f;
    inline constexpr float NotificationPaddingRight = 8.0f;
    inline constexpr float NotificationPaddingY     = 10.0f;
    inline constexpr float NotificationGap          = 10.0f;
    inline constexpr float NotificationLine         = 19.0f;
    inline constexpr float BadgeHeight              = 18.0f;
    inline constexpr float BadgePadding             = 7.0f;
    inline constexpr Color NotificationHover        = FromRgb(0x2f3035);

    // Text that is read at length, and the most lines a drop-down list shows without scrolling
    inline constexpr float ParagraphLine = 20.0f;
    inline constexpr int   ComboLines    = 10;

    // A row of a log, which is roomier than a list's
    inline constexpr float LogRowHeight  = 26.0f;
    inline constexpr float LogRowPadding = 12.0f;
    inline constexpr float LogRowGap     = 9.0f;

    // What adds to a panel's end: a dashed frame under a line
    inline constexpr Color AddButtonBorder       = PopupBorder;
    inline constexpr Color AddButtonBorderActive = FromRgb(0x77787f);
    inline constexpr float AddButtonMargin       = 8.0f;
    inline constexpr float AddButtonRadius       = 6.0f;
    inline constexpr float DashLength            = 3.0f;

    // Popups, menus and dialogs. Every other corner has theme::Radius.
    inline constexpr float PopupRadius  = 7.0f;
    inline constexpr float DialogRadius = 8.0f;
    inline constexpr float PopupPadding = 5.0f;
    inline constexpr float MenuLineHeight = 28.0f;

    // How much of its color is left of what can't be used
    inline constexpr float DisabledAlpha = 0.4f;
    inline constexpr float ReadOnlyAlpha = 0.55f;

    // A dialog: how wide, what is around its content, and between its parts
    inline constexpr float DialogWidth          = 440.0f;
    inline constexpr float DialogPaddingX       = 20.0f;
    inline constexpr float DialogPaddingTop     = 18.0f;
    inline constexpr float DialogPaddingBottom  = 16.0f;
    inline constexpr float DialogTitleBelow     = 8.0f;
    inline constexpr float DialogParagraphGap   = 5.0f;
    inline constexpr float DialogFieldAbove     = 12.0f;
    inline constexpr float DialogProblemAbove   = 6.0f;
    inline constexpr float DialogProblemLine    = 16.0f;
    inline constexpr float DialogButtonsAbove   = 18.0f;
    inline constexpr Color DialogButtonHover    = FromRgb(0x404148);
    inline constexpr Color DialogDelete         = FromRgb(0xff7a8c);

    // The least a panel that floats in a tab head of its own can be
    inline constexpr float MinFloatingWidth     = 320.0f;

    // The docking targets: a button with a small picture of the half it stands for, and the preview of where it goes
    inline constexpr float DockButtonSize       = 34.0f;
    inline constexpr Color DockButton           = FromRgb(0x26272b);
    inline constexpr Color DockButtonBorder     = PopupBorder;
    inline constexpr float DockPictureWidth     = 18.0f;
    inline constexpr float DockPictureHeight    = 16.0f;
    inline constexpr float DockShadowSpread     = 8.0f;
    inline constexpr float DockShadowOffset     = 2.0f;
    inline constexpr int   DockShadowLayers     = 6;
    inline constexpr Color DockShadowLayer      = { 0.0f, 0.0f, 0.0f, 0.1f };
    inline constexpr float DockPreviewAlpha     = 0.12f;

    // A window of settings: the column of pages, and a page
    inline constexpr float PageNavWidth         = 180.0f;
    inline constexpr float PageNavTop           = 12.0f;
    inline constexpr float PageNavRow           = 32.0f;
    inline constexpr float PageNavStart         = 18.0f;
    inline constexpr float PagePaddingX         = 28.0f;
    inline constexpr float PagePaddingY         = 22.0f;
    inline constexpr float PageTitleBelow       = 7.0f;
    inline constexpr float PageIntroBelow       = 20.0f;

    // A setting on a line: its name, its field and what it is for
    inline constexpr float SettingLabelWidth    = 190.0f;
    inline constexpr float SettingFieldWidth    = 260.0f;
    inline constexpr float SettingGap           = 12.0f;
    inline constexpr float SettingHeight        = 36.0f;

    // A box of lines, and what is in them
    inline constexpr float BoxRadius            = 6.0f;
    inline constexpr float BoxBelow             = 12.0f;
    inline constexpr Color BoxLineOpen          = FromRgb(0x24252a);
    inline constexpr Color BoxDetail            = FromRgb(0x1a1b1e);
    inline constexpr Color KeyCap               = FromRgb(0x33343a);
    inline constexpr Color KeyCapShade          = FromRgb(0x1b1c1f);
    inline constexpr Color KeyCapHover          = FromRgb(0x44454c);
    inline constexpr Color KeyCapGamepad        = FromRgb(0x9fbde0);
    inline constexpr Color KeyCapRemove         = FromRgb(0x4a4b53);
    inline constexpr Color KeyCapRemoveHover    = FromRgb(0x5a5b64);
    inline constexpr Color KeyCapListening      = FromRgb(0x331a20);
    inline constexpr float KeyCapHeight         = 20.0f;
    inline constexpr float KeyCapLeast          = 30.0f;
    inline constexpr float KeyCapPadding        = 8.0f;
    inline constexpr float KeyCapGap            = 5.0f;
    inline constexpr float FoldSize             = 22.0f;
    inline constexpr float RemoveSize           = 26.0f;
    inline constexpr Color CircleLine           = FromRgb(0x45464c);
    inline constexpr float StickSize            = 92.0f;
    inline constexpr float StickDot             = 14.0f;
    inline constexpr float LampSize             = 46.0f;
    inline constexpr float DropHeight           = 104.0f;
    inline constexpr float DropBall             = 16.0f;
    inline constexpr Color DropBallColor        = FromRgb(0xb9bac0);

    // The table of which layers collide
    inline constexpr float MatrixNameWidth      = 110.0f;
    inline constexpr float MatrixCell           = 30.0f;
    inline constexpr float MatrixGap            = 2.0f;
    inline constexpr float MatrixHeadHeight     = 78.0f;

    // The message of a view that has no picture
    inline constexpr float ViewIconSize   = 48.0f;
    inline constexpr float ViewMessageGap = 10.0f;

    // Seconds
    inline constexpr float TabSlide          = 0.15f;
    inline constexpr float DialogFade        = 0.15f;
    inline constexpr float NotificationSlide = 0.25f;
    inline constexpr float NotificationRise  = 10.0f; // how far below its place it starts
}
