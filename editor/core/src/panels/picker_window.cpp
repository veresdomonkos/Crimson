#include "crimson/editor/panels/picker_window.hpp"

#include <algorithm>
#include <iterator>
#include <utility>

#include <crimson/core/lowercase.hpp>

#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/menus.hpp"

namespace crimson::editor
{
    constexpr const char* kPopupId = "##Picker";

    // Of the window, which is as wide as the panel of its field in between
    constexpr float kMinWidth = 330.0f;
    constexpr float kMaxWidth = 420.0f;
    constexpr float kListHeight = 340.0f;

    // For the search's hint: "materials", "meshes", "entities"
    static std::string Plural(std::string kind)
    {
        kind = Lowercase(std::move(kind));

        if (kind.ends_with('y'))
            return kind.substr(0, kind.size() - 1) + "ies";

        const bool hisses = kind.ends_with('s') || kind.ends_with('x') || kind.ends_with("sh") || kind.ends_with("ch");
        return kind + (hisses ? "es" : "s");
    }

    static int IndexOf(const std::vector<PickerEntry>& entries, const PickerKey& key)
    {
        const auto it = std::ranges::find(entries, key, &PickerEntry::Key);
        return it == entries.end() ? -1 : static_cast<int>(it - entries.begin());
    }

    namespace picker_entries
    {
        std::vector<PickerEntry> Matching(const std::vector<PickerEntry>& entries, std::string_view search)
        {
            const std::string needle = Lowercase(std::string(search));
            if (needle.empty())
                return entries;

            std::vector<PickerEntry> matching;
            std::ranges::copy_if(entries, std::back_inserter(matching), [&](const PickerEntry& entry)
            {
                return !entry.Unsearched && (Lowercase(entry.Name).contains(needle) || Lowercase(entry.Within).contains(needle));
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

    void PickerWindow::Open(ui::WidgetId owner, PickerContent content, PickerKey current, ui::Rect anchor)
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
        m_anchor = anchor;
    }

    PickerWindow::View PickerWindow::GetView() const
    {
        const auto chosen = m_views.find(m_content.Kind);
        if (chosen != m_views.end())
            return chosen->second;

        return m_content.StartsAsPictures ? View::Grid : View::List;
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

        bool pictures = IsGrid();
        const std::string hint = "Search " + Plural(m_content.Kind);

        ui::SearchPopup popup(kPopupId, { .Anchor = m_anchor, .MinWidth = kMinWidth, .MaxWidth = kMaxWidth, .ListHeight = kListHeight,
            .Hint = hint, .Pictures = m_content.Picture ? &pictures : nullptr, .Footer = pictures }, m_search);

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

        if (pictures != IsGrid())
        {
            SetView(pictures ? View::Grid : View::List);
            m_scrollToSelected = true;
        }

        if (popup.SearchChanged())
            SetSearch(m_search);

        int selectedIndex = IndexOf(m_matching, m_selected);

        const int columns = pictures ? ui::SearchPopup::kTileColumns : 1;

        // A list has nothing left and right of an entry
        const glm::ivec2 step = popup.Step();
        const int dx = pictures ? step.x : 0;

        if (dx != 0 || step.y != 0)
        {
            if (const int moved = picker_entries::MoveSelection(selectedIndex, static_cast<int>(m_matching.size()), dx, step.y, columns); moved >= 0)
            {
                Choose(m_matching[moved].Key);
                selectedIndex = moved;
                m_scrollToSelected = true;
            }
        }

        if (popup.Confirmed())
            Confirm();

        if (m_open)
            DrawEntries(popup, selectedIndex);

        // What is chosen is said under the tiles, which have room for its name only
        if (pictures)
        {
            const int chosen = IndexOf(m_content.Entries, m_selected);
            popup.Footer(chosen < 0 ? "" : m_content.Entries[chosen].Name, chosen < 0 ? "" : m_content.Entries[chosen].Context);
        }

        if (!m_open)
            popup.Close();
    }

    void PickerWindow::DrawEntries(ui::SearchPopup& popup, int selectedIndex)
    {
        const int count = static_cast<int>(m_matching.size());

        if (count == 0)
            popup.Note("Nothing found");

        const auto scrollTo = [&](int first, int end, int perLine)
        {
            const bool here = m_scrollToSelected && selectedIndex >= first && selectedIndex < end;
            return here ? std::optional((selectedIndex - first) / perLine) : std::nullopt;
        };

        if (IsGrid())
        {
            constexpr int kColumns = ui::SearchPopup::kTileColumns;

            ui::ForVisibleRows((count + kColumns - 1) / kColumns, [&](int line)
            {
                for (int index = line * kColumns; index < std::min((line + 1) * kColumns, count); ++index)
                    DrawEntry(popup, index, index == selectedIndex, index - line * kColumns);
            }, scrollTo(0, count, kColumns));
        }
        else
        {
            // Apart from the first one of another kind, with a line between
            const auto apart = static_cast<int>(std::ranges::find(m_matching, true, &PickerEntry::Apart) - m_matching.begin());

            const auto lines = [&](int first, int end)
            {
                ui::ForVisibleRows(end - first, [&](int line) { DrawEntry(popup, first + line, first + line == selectedIndex, std::nullopt); },
                    scrollTo(first, end, 1));
            };

            lines(0, apart);

            if (apart < count)
            {
                if (apart > 0)
                    popup.Separator();

                lines(apart, count);
            }
        }

        m_scrollToSelected = false;
    }

    void PickerWindow::DrawEntry(ui::SearchPopup& popup, int index, bool selected, std::optional<int> column)
    {
        const PickerEntry& entry = m_matching[index];
        const ui::IdScope scope(index);
        const bool none = std::visit([](const auto& id) { return !id; }, entry.Key);

        ui::SearchEntry look{
            .Text = entry.Name,
            .Detail = entry.Context,
            .Icon = entry.Icon,
            .IconColor = entry.IconColor,
            .Blank = none,
            .Selected = selected,
            .Tooltip = entry.Tooltip };

        if (m_content.Picture && !none)
            look.Picture = [this, &entry] { return m_content.Picture(entry); };

        const ui::ListRowResult result = column ? popup.Tile("##Tile", look, *column) : popup.Line("##Line", look);

        if (result.Clicked)
            Choose(entry.Key);

        if (result.DoubleClicked)
            Confirm();

        if (selected && m_scrollToSelected)
            ui::ScrollIntoView();
    }
}
