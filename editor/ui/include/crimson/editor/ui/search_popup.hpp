#pragma once
#include <functional>
#include <string>
#include <string_view>

#include <glm/vec2.hpp>

#include <crimson/renderer/resource_handles.hpp>

#include "crimson/editor/ui/types.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor::ui
{
    // What a line or a tile of a SearchPopup shows
    struct SearchEntry
    {
        std::string_view Text;
        std::string_view Detail;      // muted at the right end of a line, such as where it is from
        const char* Icon = nullptr;
        Color IconColor;

        // Shown instead of the icon where it gives one. Asked only for what is on screen, each frame, as a picture can still
        // be loading.
        std::function<TextureHandle()> Picture;

        bool Blank = false;           // it stands for nothing: a dashed circle, and muted text
        bool Selected = false;        // it is what is chosen
        bool Highlighted = false;     // lit, as what Enter would take
        bool Enabled = true;
        std::string_view Tooltip;
    };

    struct SearchPopupOptions
    {
        // What the popup goes with, on the screen. It is under it, or over it where there is more room, and their right
        // edges are in line. It is as wide, within the two widths.
        Rect Anchor;
        float MinWidth = 0.0f;
        float MaxWidth = 0.0f;        // 0 for no limit

        float ListHeight = 0.0f;      // less where the screen has no room for it
        std::string_view Hint;        // of the search
        bool* Pictures = nullptr;     // for what can be shown as pictures too, with a button for each way
        bool Footer = false;          // a line under the list, which Footer draws
    };

    // A popup with a search on top and a list under it, in lines or in tiles. Like Popup it is opened with Popup::Open and
    // closes when clicked away from, and also on Escape. The arrow keys are the content's own: Step and Confirmed say what
    // was asked for, and the caller says which entry is lit.
    //
    //   if (SearchPopup popup("##Add", options, m_search); popup)
    //   {
    //       popup.Heading("Engine");
    //       if (popup.Line("##Light", { .Text = "Light" }).Clicked)
    //           ...
    //   }
    class SearchPopup
    {
    public:
        static constexpr int kTileColumns = 4;

        SearchPopup(std::string_view id, const SearchPopupOptions& options, std::string& search);
        ~SearchPopup();

        SearchPopup(const SearchPopup&) = delete;
        SearchPopup& operator=(const SearchPopup&) = delete;

        explicit operator bool() const { return m_open; }

        [[nodiscard]] bool IsAppearing() const { return m_appearing; }
        [[nodiscard]] bool SearchChanged() const { return m_searchChanged; }

        // The arrow keys pressed this frame. Left and right only while there is no search, where they move in the text.
        [[nodiscard]] glm::ivec2 Step() const { return m_step; }

        // Enter was pressed
        [[nodiscard]] bool Confirmed() const { return m_confirmed; }

        void Close();

        // Of the list, each under the last
        void Heading(std::string_view text);
        void Separator();
        void Note(std::string_view text); // muted and centered, such as for a search that finds nothing
        ListRowResult Line(std::string_view id, const SearchEntry& entry);

        // Of a list in tiles, kTileColumns side by side: the index says where in its line it goes
        ListRowResult Tile(std::string_view id, const SearchEntry& entry, int column);

        // Ends the list and draws the line under it, for one that asked for it
        void Footer(std::string_view name, std::string_view detail);
    private:
        void EndList();

        bool m_open = false;
        bool m_appearing = false;
        bool m_searchChanged = false;
        bool m_confirmed = false;
        bool m_inList = false;
        float m_listPadding = 0.0f;
        glm::ivec2 m_step{ 0 };
    };
}
