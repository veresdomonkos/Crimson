#pragma once
#include <cstddef>
#include <functional>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include <glm/vec2.hpp>

#include "crimson/editor/ui/widgets.hpp"

// The parts of a window of settings: the column of its pages, and on a page boxes of lines, with what is in them. Positions
// and widths are in pixels at 100%.
namespace crimson::editor::ui::page
{
    // The column of pages at the left, whose rest the page takes. Returns the one that was clicked.
    std::optional<size_t> Navigation(std::span<const std::string_view> names, size_t selected);

    // The page beside it, which scrolls, under its title and what it is about
    class Body
    {
    public:
        Body(std::string_view id, std::string_view title, std::string_view intro);
        ~Body();

        Body(const Body&) = delete;
        Body& operator=(const Body&) = delete;

        explicit operator bool() const { return m_visible; }
    private:
        bool m_visible;
    };

    // A setting on a line of its own: its name, its field, which is drawn while it lives, and what it is for
    class Setting
    {
    public:
        // The hint has to outlive it
        Setting(std::string_view label, std::string_view hint);
        ~Setting();

        Setting(const Setting&) = delete;
        Setting& operator=(const Setting&) = delete;
    private:
        std::string_view m_hint;
        glm::vec2 m_start;
        float m_right; // of the page, past which the hint goes under the field
    };

    // A frame around lines
    class Box
    {
    public:
        Box();
        ~Box();

        Box(const Box&) = delete;
        Box& operator=(const Box&) = delete;
    private:
        glm::vec2 m_start;
        float m_width;
    };

    struct LineOptions
    {
        float Height = 38.0f;
        bool Rule = true;   // a line above it, which the first of a box doesn't have
        bool Lights = false; // under the pointer, as what a click does something to
        bool Open = false;  // of what is unfolded under it
    };

    // One line of a box, over its whole width. What is on it is placed across it with At.
    class Line
    {
    public:
        explicit Line(std::string_view id, LineOptions options = {});
        ~Line();

        Line(const Line&) = delete;
        Line& operator=(const Line&) = delete;

        // On the line itself, and not on something on it
        [[nodiscard]] bool Clicked() const { return m_clicked; }
        [[nodiscard]] float Width() const; // in pixels at 100%

        // The next item starts so far from the left, or ends so far from the right, in the middle of the line's height
        void At(float x, float itemHeight) const;
        void AtRight(float fromRight, float width, float itemHeight) const;

        // The next item's text is where Named draws the name, for a field in its place
        void AtName(float x, float fieldHeight) const;

        void Text(float x, std::string_view text, TextStyle style = TextStyle::Normal, bool bold = false, bool small = false) const;
        void TextRight(float fromRight, std::string_view text, TextStyle style = TextStyle::Muted) const;

        // A name, and under it what kind of thing it is of
        void Named(float x, std::string_view name, std::string_view detail) const;
    private:
        glm::vec2 m_min;
        glm::vec2 m_size;
        bool m_clicked = false;
    };

    // The arrow of what folds, and whether it is out. Returns true when clicked.
    bool Fold(std::string_view id, bool open);

    // The quiet x that removes what its line is of
    bool Remove(std::string_view id, std::string_view tooltip);

    enum class NameStyle
    {
        Heading, // of a box: bold, with no background until it is pointed at
        Title,   // the same, not bold, over a line's detail
        Field
    };

    // A field for a name, `width` wide
    bool NameField(std::string_view id, std::string& name, float width, NameStyle style);

    // The last line of a box, which adds one more: a + and what it adds
    [[nodiscard]] bool AddLine(std::string_view label);

    struct CapOptions
    {
        bool Gamepad = false;
        bool Down = false;      // held on the device
        bool Listening = false; // waits for what is pressed next
        bool Removable = false; // under the pointer it is an x
        bool Selected = false;
        bool Choice = false;    // one of a row of choices, which is a little larger
        bool Inert = false;     // only shows the key: nothing lights it, and a click goes to what is under it
    };

    struct CapResult
    {
        bool Clicked = false;
        bool RightClicked = false;
    };

    // A key or a button as it is printed, a number, or a small choice
    CapResult KeyCap(std::string_view id, std::string_view label, CapOptions options = {});
    [[nodiscard]] float KeyCapWidth(std::string_view label);

    // The quiet + after the caps
    CapResult Plus(std::string_view id);

    // What is wrong, in the color of a warning with its icon, and a muted sentence, both small
    void Warning(std::string_view text);
    [[nodiscard]] float WarningWidth(std::string_view text);
    // What an open line unfolds to: two columns of equal width, and a narrow one at the right for what is tried out
    class Detail
    {
    public:
        static constexpr int kColumns = 3;

        Detail();
        ~Detail();

        Detail(const Detail&) = delete;
        Detail& operator=(const Detail&) = delete;

        // What is drawn after it is in the column, from its top
        void Column(int column);

        // Under the column's heading: a part's name, and the next item after it. Wrap moves to the next line of the part
        // when the item, `width` wide in pixels on screen, doesn't fit the column anymore.
        void Part(std::string_view label, bool field = false); // a field is a little higher than a cap
        void Wrap(float width);

        void Heading(std::string_view text, bool gamepad = false);

        // Ends the last part, for what comes under them
        void EndParts();

        // A circle with a dot where a direction is, or a lamp that is lit while a button is held, and the value under it
        void Stick(glm::vec2 value, std::string_view caption);
        void Lamp(bool on, std::string_view caption);
    private:
        void Caption(std::string_view caption);
        void EndColumn();
    private:
        glm::vec2 m_start;
        float m_width;
        float m_bottom = 0.0f;
        float m_left = 0.0f;  // of the current column
        float m_right = 0.0f;
        float m_partStart = 0.0f;
        std::optional<float> m_partTop;
        bool m_inColumn = false;
    };

    // Room inside a box, around what is not a line
    class Padded
    {
    public:
        Padded();
        ~Padded();

        Padded(const Padded&) = delete;
        Padded& operator=(const Padded&) = delete;
    };

    // A ball in a box, `fallen` of the way to the other side, falling or rising, with a sentence under it
    void Drop(float fallen, bool rises, std::string_view caption);

    struct Cell
    {
        size_t Row = 0;
        size_t Column = 0; // of the names, the same as a row's

        bool operator==(const Cell&) const = default;
    };

    struct PairsResult
    {
        std::optional<Cell> Clicked;
        std::optional<Cell> Hovered;
    };

    // A box for each pair of the names, with the columns' names at an angle and the last one first, so that each pair is
    // there once. The names of the lit cell are white.
    PairsResult PairTable(std::span<const std::string> names, const std::function<bool(Cell)>& checked, std::optional<Cell> lit);

    // Says which two a cell is about: the parts between are bold
    void Sentence(std::initializer_list<std::string_view> mutedAndBold);
}
