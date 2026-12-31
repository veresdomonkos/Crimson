#pragma once
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <crimson/renderer/resource_handles.hpp>
#include <crimson/reflection/asset_id.hpp>
#include <crimson/reflection/entity_id.hpp>

#include "crimson/editor/ui/search_popup.hpp"
#include "crimson/editor/ui/types.hpp"

namespace crimson::editor
{
    // What a field picks. The two kinds of id can't be mixed up, and a field gets the kind it opened the window with.
    using PickerKey = std::variant<AssetID, EntityID>;

    struct PickerEntry
    {
        PickerKey Key; // an empty id for None
        std::string Name;
        std::string Within;         // what it is in, which the search looks in too: a folder, a source file, or the entities above
        std::string Context;        // the muted text beside the name
        std::string Tooltip;        // what hovering it shows, if anything
        const char* Icon = nullptr; // none for None
        ui::Color IconColor;
        bool Apart = false;         // of another kind than those before it, such as the engine's own, with a line between
        bool Unsearched = false;    // stands for no particular thing, such as None, so a search leaves it out
    };

    // What the window lists for a field, as it is when the window opens. What is made meanwhile shows the next time.
    struct PickerContent
    {
        std::string Kind;                 // of what is picked, such as "Material": the search says it, and its view is kept by it
        std::vector<PickerEntry> Entries; // None first, if it can be picked

        // The picture of an entry, or none for its icon. Without this there is only the list. Asked each frame for what is on
        // screen, as a picture can still be loading.
        std::function<TextureHandle(const PickerEntry&)> Picture;

        bool StartsAsPictures = false; // until the other view is chosen for the kind
    };

    namespace picker_entries
    {
        // Those with the search in their name or in what they are in, without regard to case. All of them without a search.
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

        // Clears the search and any choice. The owner is the field's id, and the anchor what its window goes with, as
        // ui::SearchPopupOptions has it.
        void Open(ui::WidgetId owner, PickerContent content, PickerKey current, ui::Rect anchor);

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

        // Of the kind that is open, kept for the next time. Content without pictures is a list either way.
        void SetView(View view) { m_views[m_content.Kind] = view; }

        [[nodiscard]] View GetView() const;

        // The views that were chosen, by kind
        [[nodiscard]] const std::map<std::string, View>& Views() const { return m_views; }
        void SetViews(std::map<std::string, View> views) { m_views = std::move(views); }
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

        [[nodiscard]] bool IsGrid() const { return m_content.Picture && GetView() == View::Grid; }
        void DrawEntries(ui::SearchPopup& popup, int selectedIndex);
        void DrawEntry(ui::SearchPopup& popup, int index, bool selected, std::optional<int> column);

        ui::WidgetId m_owner = 0;
        PickerContent m_content;
        PickerKey m_selected;
        PickerKey m_original; // what the field had when the picker opened
        std::optional<PickerKey> m_pending;
        bool m_changed = false; // something was applied since it opened
        std::string m_search;
        std::vector<PickerEntry> m_matching; // of the content's entries, for the search
        std::map<std::string, View> m_views; // by kind, for those whose view was chosen
        bool m_open = false;
        bool m_wasOpen = false;    // it was open when the panels last finished drawing
        bool m_fieldDrawn = false; // the field that opened it was drawn since the last EndFrame
        bool m_justOpened = false;
        bool m_scrollToSelected = false;
        ui::Rect m_anchor;
    };
}
