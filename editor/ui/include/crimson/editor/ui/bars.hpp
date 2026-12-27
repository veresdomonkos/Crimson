#pragma once
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "crimson/editor/ui/types.hpp"

// The lines across a panel that hold what acts on the whole of it, for a panel that is flush with its window
namespace crimson::editor::ui
{
    // At the top, over a line. What is drawn while it lives goes into it.
    class Toolbar
    {
    public:
        Toolbar();
        ~Toolbar();

        Toolbar(const Toolbar&) = delete;
        Toolbar& operator=(const Toolbar&) = delete;

        // The width a search box in it has: its usual one, or all there is
        [[nodiscard]] float SearchWidth() const;

        // Before the next item on the line
        void Gap() const;

        // The next item, and those after it, end at the right of the bar, so this is their width together
        void Right(float width) const;

        // What is drawn after it goes on another line of the bar, such as what doesn't fit beside the search
        void Wrap();

        // The room left and right of what is in it
        [[nodiscard]] float Padding() const;
    private:
        float m_below;
    };

    // For what a panel draws in its tab head: what follows, that wide, ends at the right of the room, in its middle
    void AlignInHead(const Rect& room, float width);

    // Keys as badges and what pressing them does, which can be empty, as one item. Its width is what it takes.
    [[nodiscard]] float KeyHintWidth(std::initializer_list<std::string_view> keys, std::string_view text);
    void KeyHint(std::initializer_list<std::string_view> keys, std::string_view text);

    // At the bottom of the window, under a line: a muted note at the left, and at the right the size of what is shown
    class Footer
    {
    public:
        // What it takes of the window's height, for what is above it
        [[nodiscard]] static float Height();

        Footer();

        // Cut off before the slider, with the whole of it on hover
        void Note(std::string_view text, std::optional<Color> color = std::nullopt) const;

        // Without a number field, as the size is seen. Returns true when it changed.
        bool SizeSlider(std::string_view id, float& value, float min, float max, std::string_view tooltip) const;
    private:
        float m_top;
    };

    // A path as text, each part before the last leading back to it, which lights up. Where it doesn't fit, its first parts
    // are left out. Returns the one that was clicked.
    [[nodiscard]] std::optional<size_t> Crumbs(std::span<const std::string> parts);
}
