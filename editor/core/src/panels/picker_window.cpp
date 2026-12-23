#include "crimson/editor/panels/picker_window.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iterator>
#include <utility>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/menus.hpp"
#include "crimson/editor/ui/painter.hpp"
#include "crimson/editor/ui/widgets.hpp"
#include "crimson/editor/ui/window.hpp"

namespace crimson::editor
{
    constexpr const char* kPopupId = "##Picker";
    constexpr int kGridColumns = 4;

    // The window is sized in ems, so the popup keeps its size while the entries change
    constexpr float kBodyWidthEms = 22.0f;
    constexpr float kBodyHeightEms = 24.0f;

    static std::string Lowered(std::string_view text)
    {
        std::string lowered(text);
        std::ranges::transform(lowered, lowered.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return lowered;
    }

    static int IndexOf(const std::vector<PickerEntry>& entries, const PickerKey& key)
    {
        const auto it = std::ranges::find(entries, key, &PickerEntry::Key);
        return it == entries.end() ? -1 : static_cast<int>(it - entries.begin());
    }

    static bool IsNone(const PickerEntry& entry)
    {
        return std::visit([](const auto& id) { return !id; }, entry.Key);
    }

    namespace picker_entries
    {
        std::vector<PickerEntry> Matching(const std::vector<PickerEntry>& entries, std::string_view search)
        {
            const std::string needle = Lowered(search);
            if (needle.empty())
                return entries;

            std::vector<PickerEntry> matching;
            std::ranges::copy_if(entries, std::back_inserter(matching), [&](const PickerEntry& entry)
            {
                return IsNone(entry) || Lowered(entry.Name).contains(needle) || Lowered(entry.Within).contains(needle);
            });

            return matching;
        }

        int MoveSelection(int index, int count, int dx, int dy, int columns)
        {
            if (count <= 0)
                return -1;

            if (index < 0)
                return 0;

            return std::clamp(index + dx + dy * columns, 0, count - 1);
        }
    }

    void PickerWindow::Open(ui::WidgetId owner, PickerContent content, PickerKey current, glm::vec2 below)
    {
        m_owner = owner;
        m_content = std::move(content);
        m_selected = current;
        m_original = current;
        m_pending.reset();
        m_changed = false;
        SetSearch({});
        m_open = true;
        m_fieldDrawn = true;
        m_justOpened = true;
        m_scrollToSelected = true;
        m_position = below;
    }

    void PickerWindow::Close()
    {
        m_open = false;
        m_justOpened = false;
    }

    void PickerWindow::Cancel()
    {
        if (m_changed)
        {
            m_selected = m_original;
            m_pending = m_original;
            m_changed = false;
        }

        Close();
    }

    void PickerWindow::Drop()
    {
        Close();
        m_pending.reset();
        m_changed = false;
        m_owner = 0;
    }

    void PickerWindow::Choose(PickerKey key)
    {
        m_selected = key;
        m_pending = key;
        m_changed = true;
    }

    void PickerWindow::Confirm()
    {
        m_pending = m_selected;
        Close();
    }

    void PickerWindow::SetSearch(std::string_view search)
    {
        m_search = search;
        m_matching = picker_entries::Matching(m_content.Entries, m_search);
    }

    std::optional<PickerKey> PickerWindow::TakeChoice(ui::WidgetId owner)
    {
        if (m_owner != owner)
            return std::nullopt;

        // Asked by every field each frame it is drawn, which is how the picker knows its field is still there
        m_fieldDrawn = true;

        if (!m_pending)
            return std::nullopt;

        const std::optional<PickerKey> choice = m_pending;
        m_pending.reset();
        return choice;
    }

    void PickerWindow::EndFrame()
    {
        // Before anything closes it, for the panels to draw once more after that
        m_wasOpen = m_open;

        // The field that opened it isn't drawn any more, so nothing is left to choose for
        if (!m_fieldDrawn && (m_open || m_pending))
            Drop();

        m_fieldDrawn = false;
    }

    void PickerWindow::Draw()
    {
        EndFrame();

        // Before the popup, as it closes on Escape by itself
        if (m_open && !m_justOpened && ui::input::KeyPressed(Key::Escape))
            Cancel();

        if (m_justOpened)
        {
            ui::Popup::Open(kPopupId);
            m_justOpened = false;
        }

        if (!m_open && !ui::Popup::IsOpen(kPopupId))
            return;

        const float bodyWidth = std::round(ui::FontSize() * kBodyWidthEms);
        const float bodyHeight = std::round(ui::FontSize() * kBodyHeightEms);
        const glm::vec2 padding = ui::WindowPadding();
        const glm::vec2 spacing = ui::ItemSpacing();

        // Kept on screen by what the window takes: the body, the search row, the title and the padding
        const ui::Rect work = ui::WorkArea();
        const glm::vec2 size(bodyWidth + padding.x * 2.0f, bodyHeight + ui::FrameHeight() + ui::LineHeight() + spacing.y * 2.0f + padding.y * 2.0f);
        const glm::vec2 position(std::clamp(m_position.x, work.Min.x, std::max(work.Min.x, work.Max.x - size.x)),
                                 std::clamp(m_position.y, work.Min.y, std::max(work.Min.y, work.Max.y - size.y)));

        // Without navigation, as the arrow keys are the picker's own and would move off the search box
        ui::Popup popup(kPopupId, ui::PopupOptions{ .Position = position, .NoNavigation = true });
        if (!popup)
        {
            m_open = false;
            return;
        }

        if (!m_open)
        {
            popup.Close();
            return;
        }

        {
            const ui::BoldScope bold;
            ui::Text(m_content.Title);
        }

        // The buttons for the view, for what has pictures to show in a grid
        const float buttonWidth = ui::TextSize("Grid").x + ui::FramePadding().x * 2.0f;
        const float buttonsWidth = m_content.Picture ? (buttonWidth + spacing.x) * 2.0f : 0.0f;

        const std::string hint = std::string(ui::icons::kSearch) + " Search";
        ui::NextItemWidth(bodyWidth - buttonsWidth);
        if (std::string search = m_search; ui::InputText("##Search", search, ui::InputOptions{ .Hint = hint, .Focus = popup.IsAppearing() }))
            SetSearch(search);

        const bool typing = ui::item::Active() && !m_search.empty();

        if (m_content.Picture)
        {
            const ui::Row row(true);

            if (ui::ToggleButton("List", m_view == View::List, glm::vec2(buttonWidth, 0.0f)))
                m_view = View::List;

            if (ui::ToggleButton("Grid", m_view == View::Grid, glm::vec2(buttonWidth, 0.0f)))
                m_view = View::Grid;
        }

        int selectedIndex = IndexOf(m_matching, m_selected);

        const bool grid = IsGrid();
        const int columns = grid ? kGridColumns : 1;

        // The left and right arrows move the cursor in the search box while there is something to move through
        int dx = 0;
        int dy = 0;
        if (ui::input::KeyPressed(Key::Up, true)) dy = -1;
        if (ui::input::KeyPressed(Key::Down, true)) dy = 1;
        if (grid && !typing && ui::input::KeyPressed(Key::Left, true)) dx = -1;
        if (grid && !typing && ui::input::KeyPressed(Key::Right, true)) dx = 1;

        if (dx != 0 || dy != 0)
        {
            if (const int moved = picker_entries::MoveSelection(selectedIndex, static_cast<int>(m_matching.size()), dx, dy, columns); moved >= 0)
            {
                Choose(m_matching[moved].Key);
                selectedIndex = moved;
                m_scrollToSelected = true;
            }
        }

        if (ui::input::KeyPressed(Key::Enter) || ui::input::KeyPressed(Key::KeypadEnter))
            Confirm();

        if (m_open)
            DrawEntries(selectedIndex);

        if (!m_open)
            popup.Close();
    }

    void PickerWindow::DrawEntries(int selectedIndex)
    {
        const float width = std::round(ui::FontSize() * kBodyWidthEms);
        const float height = std::round(ui::FontSize() * kBodyHeightEms);

        const float rowWidth = width - ui::ScrollbarSize();
        const float tileSize = std::floor((rowWidth - ui::ItemSpacing().x * (kGridColumns - 1)) / kGridColumns);

        const bool grid = IsGrid();
        const int columns = grid ? kGridColumns : 1;
        const int count = static_cast<int>(m_matching.size());

        const ui::Region region("##Entries", glm::vec2(width, height));

        const auto drawLine = [&](int line)
        {
            const ui::Row row;

            for (int index = line * columns; index < std::min((line + 1) * columns, count); ++index)
            {
                const ui::IdScope scope(index);
                const bool selected = index == selectedIndex;

                if (grid)
                    DrawTile(m_matching[index], selected, tileSize);
                else
                    DrawRow(m_matching[index], selected, rowWidth);

                if (selected && m_scrollToSelected)
                    ui::ScrollHere(0.5f);
            }
        };

        const bool scrolls = m_scrollToSelected && selectedIndex >= 0;
        ui::ForVisibleRows((count + columns - 1) / columns, drawLine, scrolls ? std::optional(selectedIndex / columns) : std::nullopt);

        m_scrollToSelected = false;
    }

    void PickerWindow::DrawTile(const PickerEntry& entry, bool selected, float size)
    {
        const ui::TileLayout tile = ui::Tile("##Tile", size, selected);
        if (tile.Clicked)
            Choose(entry.Key);

        if (ui::item::DoubleClicked())
            Confirm();

        if (!entry.Tooltip.empty())
            ui::Tooltip(entry.Tooltip, ui::TooltipDelay::None);

        ui::Painter painter;

        // Only pictures that are on screen get loaded
        if (entry.Icon)
            painter.Picture(tile.Icon, ui::item::Visible() ? m_content.Picture(entry) : TextureHandle{}, entry.Icon, entry.IconColor);

        painter.ClippedText(tile.LabelPosition, tile.LabelWidth, entry.Name, ui::theme::Text);
    }

    void PickerWindow::DrawRow(const PickerEntry& entry, bool selected, float width)
    {
        // Drawn rather than a Selectable, whose highlight is square and reaches past the row into the spacing, where
        // the child cuts it off at the top and on the left
        const float rowHeight = ui::LineHeight() + ui::FramePadding().y * 2.0f;
        const bool clicked = ui::HitArea("##Row", glm::vec2(width, rowHeight));
        const ui::Rect row = ui::item::Bounds();

        if (clicked)
            Choose(entry.Key);

        if (ui::item::DoubleClicked())
            Confirm();

        if (!entry.Tooltip.empty())
            ui::Tooltip(entry.Tooltip, ui::TooltipDelay::None);

        ui::Painter painter;

        if (selected)
            painter.FillRect(row, ui::theme::Selection, ui::FrameRounding());
        else if (ui::item::Hovered())
            painter.FillRect(row, ui::theme::Hover, ui::FrameRounding());

        float x = row.Min.x + ui::FramePadding().x;
        const float y = row.Min.y + ui::FramePadding().y;

        if (entry.Icon)
        {
            painter.Text(glm::vec2(x, y), entry.IconColor, entry.Icon);
            x += ui::TextSize(entry.Icon).x + ui::InnerSpacing().x;
        }

        painter.Text(glm::vec2(x, y), ui::theme::Text, entry.Name);

        // What the name doesn't say, small and muted beside it
        if (!entry.Context.empty())
        {
            x += ui::TextSize(entry.Name).x + ui::InnerSpacing().x;

            const float size = ui::theme::Scaled(ui::theme::FontSmall);
            painter.Text(glm::vec2(x, row.Min.y + (rowHeight - size) * 0.5f), ui::theme::TextMuted, entry.Context, ui::Font::Regular, size);
        }
    }
}
