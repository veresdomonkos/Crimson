#pragma once
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include <glm/vec2.hpp>

#include <crimson/renderer/resource_handles.hpp>

#include "crimson/editor/ui/types.hpp"

namespace crimson::editor::ui
{
    enum class TextStyle
    {
        Normal,
        Muted
    };

    void Text(std::string_view text, TextStyle style = TextStyle::Normal);
    void Text(std::string_view text, Color color);

    // Wraps at the width from where it starts, or at the edge of the window for 0
    void WrappedText(std::string_view text, Color color, float wrapWidth = 0.0f);
    void Bullet(std::string_view text);

    // Wrapped at the edge of the window, with more room between its lines, for what is read at length
    void Paragraph(std::string_view text, Color color);

    // A muted line of text for when a panel has nothing to show yet, centered in what is left of it
    void EmptyHint(std::string_view text);

    // What a view says when it has no picture to show: the rest of the window darker than the panels, and in its middle an
    // icon, what is the matter and what to do about it
    void ViewMessage(const char* icon, std::string_view text, std::string_view hint);

    enum class ButtonSize
    {
        Fit,
        Fill
    };

    [[nodiscard]] bool Button(std::string_view label, ButtonSize size = ButtonSize::Fit);

    // What adds something to a panel's end: under a line across the panel, a + and the label in a dashed frame over its
    // whole width. It is lighter with the pointer on it, and while what it opened is open.
    [[nodiscard]] bool AddButton(std::string_view label, bool open = false);

    // The main action of a dialog or a form. The only button with the accent.
    [[nodiscard]] bool PrimaryButton(std::string_view label);
    [[nodiscard]] bool SmallButton(std::string_view label);

    // A button that stays pressed while its setting is on
    [[nodiscard]] bool ToggleButton(std::string_view label, bool on, glm::vec2 size = {});

    // A toggle whose text is in a status color while it is on, and muted while it is off
    [[nodiscard]] bool TintedToggle(std::string_view label, bool on, Color tint);
    [[nodiscard]] float TintedToggleWidth(std::string_view label);

    // An icon in a bar, which has a background only under the pointer and while what it stands for is on
    // The color is of the icon while off, for the one that stands out. A button whose icon changes has its id after "###".
    [[nodiscard]] bool ToolButton(std::string_view icon, bool on = false, std::optional<Color> color = std::nullopt);

    // A tool that says its name instead of showing an icon
    [[nodiscard]] bool ToolTextButton(std::string_view label, bool on);
    [[nodiscard]] float ToolTextWidth(std::string_view label);

    // Buttons in one field, of which the chosen one is lit, for a choice of a few that is to be seen at a glance. Returns
    // true when another was chosen.
    bool SegmentedControl(std::string_view id, std::span<const std::string_view> options, int& chosen);

    // A short upright line between two groups of tools
    void ToolDivider();

    // An icon on a field's surface, for what acts once on what the bar it is in is over
    [[nodiscard]] bool IconButton(std::string_view icon);

    // A grey box with a red tick when on, which its label clicks too. A label after "##" isn't shown.
    bool Checkbox(std::string_view label, bool& value);

    struct InputOptions
    {
        std::string_view Hint;
        bool AutoSelectAll = false;

        // Looks like a SearchBox, for a search whose text the caller keeps
        bool Search = false;

        // Only Enter counts as a change, and the field returns true then
        bool EnterConfirms = false;

        // Takes the keyboard this frame
        bool Focus = false;

        // The text can be selected and copied, but not changed
        bool ReadOnly = false;
    };

    // A text field for a string of any length. Returns true when the text changed.
    bool InputText(std::string_view id, std::string& text, InputOptions options = {});

    // What a search box matches against. Empty matches everything.
    class SearchFilter
    {
    public:
        SearchFilter();
        ~SearchFilter();

        SearchFilter(const SearchFilter&) = delete;
        SearchFilter& operator=(const SearchFilter&) = delete;

        [[nodiscard]] bool Matches(std::string_view text) const;
        [[nodiscard]] bool IsActive() const;
        void Clear();
    private:
        friend bool SearchBox(std::string_view, SearchFilter&, std::string_view);

        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };

    // A text field for a filter, with a magnifier in it, which Escape clears. Returns true when what is searched for changed.
    bool SearchBox(std::string_view id, SearchFilter& filter, std::string_view hint);

    // A drop-down list, which has its items to draw while it is open. The label is shown after it, unless it is after "##".
    class Combo
    {
    public:
        Combo(std::string_view label, std::string_view preview);
        ~Combo();

        Combo(const Combo&) = delete;
        Combo& operator=(const Combo&) = delete;

        explicit operator bool() const { return m_open; }
    private:
        bool m_open;
    };

    struct ListRowOptions
    {
        const char* Icon = nullptr;
        std::optional<Color> IconColor;
        TextureHandle Picture;
        std::string_view Before; // muted
        std::string_view Text;
        std::optional<Color> TextColor; // such as a status color
        std::string_view After; // muted and small, at the right end
        std::string_view Detail; // a muted second line
        std::optional<Color> DetailColor;
        int Count = 0; // shown at the right end from two on
        bool Muted = false;
        bool Selected = false;
        float Ping = 0.0f; // how much is left, from 1 to 0, of the mark of what was pointed at
        bool Enabled = true;
        float Height = 0.0f; // 0 for the usual one
        bool Roomy = false; // a line of a log, with more room in it
        std::string_view Tooltip; // without one, a text that is cut off is its own
    };

    enum class SliderScale
    {
        Linear,
        Logarithmic
    };

    // A thin line with the part up to the value filled and a round knob, red while it is dragged, as wide as the item width.
    // It shows no number. Returns true when the value changed.
    bool SliderTrack(std::string_view id, float& value, float min, float max, SliderScale scale = SliderScale::Linear);

    // The two are never true in the same frame, as a click is told when the mouse is let go and a double-click when it is
    // pressed the second time. A TreeRow's Clicked and a TileLayout's are the same, and ui::item::DoubleClicked says the
    // other for them.
    struct ListRowResult
    {
        bool Clicked = false;
        bool DoubleClicked = false;
    };

    // A row of a list over the whole width of the window, or a line of the popup it is in, which a click closes
    ListRowResult ListRow(std::string_view id, const ListRowOptions& options);

    struct TreeRowOptions
    {
        const char* Icon = nullptr;
        std::optional<Color> IconColor;
        std::string_view Label;
        bool Selected = false;
        bool Leaf = false;
        bool Open = false; // kept by the caller, which Toggled tells to turn round

        // The label is drawn in the muted color
        bool Muted = false;

        float Ping = 0.0f; // as a ListRow's
        bool Renaming = false; // the name is left to Rename's field
        bool Dragged = false; // it is what is being dragged, which fades it
        bool DropInto = false; // what is dragged would go into it
        std::string_view IconTooltip = {};

        // Held over it, something that is dragged opens it after a moment
        bool OpensWhenHeld = true;
    };

    // What the parts of a tree's rows are apart, from a row's left edge, for what is drawn between them
    namespace tree
    {
        [[nodiscard]] float Indent(); // what each level moves a row
        [[nodiscard]] float IconStart(int depth);
    }

    // A row of a tree, with an icon that has a color of its own. The caller keeps whether it is open, and draws the rows
    // below it while it is.
    class TreeRow
    {
    public:
        TreeRow(std::string_view id, const TreeRowOptions& options);
        ~TreeRow();

        TreeRow(const TreeRow&) = delete;
        TreeRow& operator=(const TreeRow&) = delete;

        [[nodiscard]] bool IsOpen() const { return m_open; }

        // The arrow, the keyboard or what is held over it asks to open or close it
        [[nodiscard]] bool Toggled() const { return m_toggled; }

        // The mouse was pressed on the row, other than on its arrow, and let go there without dragging it. Not on the press, so
        // that dragging a row doesn't select it.
        [[nodiscard]] bool Clicked() const { return m_clicked; }

        // A field in the place of the name, which is the last item afterwards. Returns true when Enter was pressed.
        bool Rename(std::string& name, bool focus) const;
    private:
        bool m_open = false;
        bool m_toggled = false;
        bool m_clicked = false;
        Rect m_name;
    };

    // Where a tile is among the parts a source unfolds to, which are smaller and sit on a band that starts at the source
    enum class TileRole
    {
        Alone,
        Source, // its parts follow it
        Part,
        LastPart
    };

    struct TileOptions
    {
        std::string_view Name; // in up to two lines, or one for a part, ending in "..." where there is more
        const char* Icon = nullptr;
        Color IconColor;
        std::function<TextureHandle()> Picture; // in place of the icon, asked only for a tile that is on screen
        TileRole Role = TileRole::Alone;
        bool Selected = false;
        std::optional<bool> Arrow; // of what folds out, and whether it is out
        float Ping = 0.0f; // as a ListRow's
    };

    // The arrow is part of the tile, so a click on it is none of the other two
    struct TileResult
    {
        bool Clicked = false;
        bool DoubleClicked = false;
        bool Toggled = false; // the arrow was clicked
    };

    // A square tile of a TileGrid, which is the last item afterwards
    TileResult Tile(std::string_view id, const TileOptions& options);

    // The room under a section's rows, for rows that are above the first section and in none
    void SectionEnd();

    // An invisible item over what is left of the window, for clicks and drops on nothing in it
    void RestArea(std::string_view id);

    // An invisible item over the item drawn last, so that dragging on it doesn't move the window. Returns true when it was
    // clicked.
    bool CoverLastItem(std::string_view id);

    // A picture of the scene, on the backdrop that fills the rest of the area. The picture is the last item.
    void PictureArea(const Rect& area, TextureHandle texture, const Rect& picture);

    void Image(TextureHandle texture, glm::vec2 size, bool flipY = false);

    // Over what is shown of an asset: its picture, or its icon if it has none, with its name in bold and what it is under it
    void Heading(TextureHandle picture, std::string_view icon, Color iconColor, std::string_view name, std::string_view detail);

    // For the last item
    void Tooltip(std::string_view text);

    // A click in the window on nothing in it
    [[nodiscard]] bool BackgroundClicked();
}
