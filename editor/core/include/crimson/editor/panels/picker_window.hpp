#pragma once
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <glm/vec2.hpp>

#include <crimson/renderer/resource_handles.hpp>
#include <crimson/types/asset_id.hpp>
#include <crimson/types/entity_id.hpp>

#include "crimson/editor/ui/types.hpp"

namespace crimson::editor
{
    // What a field picks. The two kinds of id can't be mixed up, and a field gets the kind it opened the window with.
    using PickerKey = std::variant<AssetID, EntityID>;

    struct PickerEntry
    {
        PickerKey Key; // an empty id for None
        std::string Name;
        std::string Within;         // what it is in, which the search looks in too: a source file, or the entities above
        std::string Context;        // the muted text beside the name, which isn't searched
        std::string Tooltip;        // what hovering it shows, if anything
        const char* Icon = nullptr; // none for None
        ui::Color IconColor;
    };

    // What the window lists for a field, as it is when the window opens. What is made meanwhile shows the next time.
    struct PickerContent
    {
        std::string Title;
        std::vector<PickerEntry> Entries; // None first, if it can be picked

        // The picture of an entry in the grid, or none for its icon. Without this there is only the list. Asked each frame for
        // what is on screen, as a picture can still be loading.
        std::function<TextureHandle(const PickerEntry&)> Picture;
    };

    namespace picker_entries
    {
        // Those with the search in their name or in what they are in, without regard to case, and None
        [[nodiscard]] std::vector<PickerEntry> Matching(const std::vector<PickerEntry>& entries, std::string_view search);

        // The index after moving by dx and dy in a grid of that many columns (1 for a list), kept within the entries.
        // Nothing selected (-1) goes to the first. -1 if there are no entries.
        [[nodiscard]] int MoveSelection(int index, int count, int dx, int dy, int columns);
    }

    // The window a field opens to pick one thing from a list, with a search. Only one is open at a time: fields open it and
    // take what it chose on the next frame, as assets and the scene change between frames.
    class PickerWindow
    {
    public:
        enum class View { List, Grid };

        // Clears the search and any choice. The owner is the field's id, and below is where its window goes.
        void Open(ui::WidgetId owner, PickerContent content, PickerKey current, glm::vec2 below);

        // Keeps a choice that wasn't taken yet, so a double-click's choice still reaches its field
        void Close();

        // Escape: closes, and chooses what the field had when the picker opened, if anything was chosen since
        void Cancel();

        [[nodiscard]] bool IsOpen() const { return m_open; }

        // Whether something is still being picked, which lasts until the panels have drawn once after it closed, as that is
        // when its field takes the choice and does what follows from it
        [[nodiscard]] bool IsInUse() const { return m_open || m_wasOpen; }

        [[nodiscard]] bool IsOpenFor(ui::WidgetId owner) const { return m_open && m_owner == owner; }

        // Selects and applies (a click, the arrow keys)
        void Choose(PickerKey key);

        // Applies the selection and closes (a double-click, Enter)
        void Confirm();

        // Kept for the next time it opens. Content without pictures is a list either way.
        void SetView(View view) { m_view = view; }

        [[nodiscard]] View GetView() const { return m_view; }
        [[nodiscard]] const PickerKey& Selected() const { return m_selected; }

        // What was chosen since the last call, once, and only for the field that opened the picker, and only while that
        // field is drawn. Every field calls it each frame it is drawn, and the picker closes once its field doesn't.
        [[nodiscard]] std::optional<PickerKey> TakeChoice(ui::WidgetId owner);

        // Closes the picker and drops a choice if the field that opened it wasn't drawn since the last call. Draw does
        // this first, so it only needs calling by itself without drawing.
        void EndFrame();

        // Call once a frame, after the panels
        void Draw();
    private:
        // Closes and drops a choice, as the field it was for is gone
        void Drop();

        void SetSearch(std::string_view search);

        [[nodiscard]] bool IsGrid() const { return m_view == View::Grid && m_content.Picture; }
        void DrawEntries(int selectedIndex);
        void DrawTile(const PickerEntry& entry, bool selected, float size);
        void DrawRow(const PickerEntry& entry, bool selected, float width);

        ui::WidgetId m_owner = 0;
        PickerContent m_content;
        PickerKey m_selected;
        PickerKey m_original; // what the field had when the picker opened
        std::optional<PickerKey> m_pending;
        bool m_changed = false; // something was applied since it opened
        std::string m_search;
        std::vector<PickerEntry> m_matching; // of the content's entries, for the search
        View m_view = View::List;
        bool m_open = false;
        bool m_wasOpen = false;    // it was open when the panels last finished drawing
        bool m_fieldDrawn = false; // the field that opened it was drawn since the last EndFrame
        bool m_justOpened = false;
        bool m_scrollToSelected = false;
        glm::vec2 m_position{ 0.0f };
    };
}
