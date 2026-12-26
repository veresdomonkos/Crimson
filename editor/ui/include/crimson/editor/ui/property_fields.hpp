#pragma once
#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include <glm/vec3.hpp>

#include "crimson/editor/ui/types.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor::ui::props
{
    using ui::SliderScale;

    // The Inspector's rows: a label in a column on the left, and the value filling the rest of the row. The column is as wide
    // in every panel, and is made wider or narrower by dragging its right edge. Every field takes what it resets to, or
    // nothing if it can't be reset. Right-clicking a row's label or its value offers "Reset to default". In a narrow panel a
    // vector's fields go under its label.
    //
    //   if (props::BeginRows("Transform"))
    //   {
    //       props::Vec3("Position", transform.Position, 0.05f, &kDefaults.Position);
    //       props::EndRows();
    //   }

    // The label column is at least this wide, and leaves the values this much of the panel
    [[nodiscard]] float ClampLabelWidth(float width, float panelWidth);

    // The labels' column, the same in every panel, in pixels at 100%. 0 sets the usual one.
    [[nodiscard]] float LabelWidth();
    void SetLabelWidth(float width);

    bool BeginRows(const char* id);
    void EndRows();

    // What pointing at the label of the next row, or list, says. A label that is cut off says its name before that.
    void NextTooltip(std::string_view tooltip);

    // A sentence among the rows, small and muted, from where the labels start and over as many lines as it takes
    void Note(std::string_view text);

    // For a row the fields below don't cover: BeginRow, then the widgets, each followed by ResetTarget if
    // right-clicking it should offer the reset, then EndRow. EndRow returns true when the reset was picked.
    void BeginRow(const char* label);
    void ResetTarget();
    bool EndRow(bool resettable);

    // The least and the most a number can be
    using NumberRange = std::pair<float, float>;

    // A number as a field of this width shows it: three decimals at most, without zeros at the end, fewer if that is what
    // fits, and as 1.2e8 if the number doesn't at all
    [[nodiscard]] std::string FitNumber(double value, float width, const std::function<float(std::string_view)>& measure);

    struct NumberOptions
    {
        float Speed = 1.0f; // how much each pixel of a drag moves it by. Shift makes that ten times as much, Alt a tenth.
        std::optional<NumberRange> Range;
        bool ClampTyped = false;     // a typed value is held to the range too, and not only a dragged one
        const char* Letter = nullptr; // in front of the number, like the X of a vector
        Color LetterColor;
        bool Compact = false;        // as low as the least that can be clicked, to line up with what is beside it
    };

    // A field that fills the item width: a click types the number, with a point or a comma, and a drag changes it. Escape
    // brings back what it was before. What doesn't fit is rounded only in what is shown. Returns true when it changed.
    bool NumberField(std::string_view id, float& value, const NumberOptions& options = {});
    bool NumberField(std::string_view id, int& value, const NumberOptions& options = {});

    // A slider and a number field next to it that shows the value and takes a typed one, filling the current item width. A
    // narrow panel has the field alone. Returns true when either changed the value.
    bool SliderField(float& value, float min, float max, SliderScale scale = SliderScale::Linear);

    // Each returns true when the value changed, by editing or by a reset. The speed is how much a number moves by for each
    // pixel it is dragged.
    bool Float(const char* label, float& value, float speed, std::optional<NumberRange> range = {}, const float* reset = nullptr);
    bool Int(const char* label, int& value, float speed, std::optional<NumberRange> range = {}, const int* reset = nullptr);
    bool String(const char* label, std::string& value, const std::string* reset = nullptr); // of any length
    bool Slider(const char* label, float& value, NumberRange range, const float* reset = nullptr);
    bool Floats(const char* label, std::span<float> values, float speed, std::optional<NumberRange> range = {}, const float* reset = nullptr); // up to 4
    bool Vec3(const char* label, glm::vec3& value, float speed, const glm::vec3* reset = nullptr);
    bool Color(const char* label, float* linearColor, int channels, const float* reset = nullptr);
    bool Checkbox(const char* label, bool& value, const bool* reset = nullptr);
    bool Combo(const char* label, int& value, const char* const* items, int count, const int* reset = nullptr);

    enum class ListKind
    {
        Editable, // entries are added, removed and moved about, and go by their number
        Fixed     // the entries are what they are, and go by their names
    };

    // What was asked of an editable list, for the caller to do to what it shows
    struct ListEdit
    {
        enum class Change
        {
            Add,    // one at the end
            Remove, // the one at Index
            Move    // the one at Index, to be at To afterwards
        };

        Change What = Change::Add;
        size_t Index = 0;
        size_t To = 0;
    };

    // A list with its name and how many entries it has in a line that folds it, and the entries under it while it is open.
    // Without a count it is a group, like the fields of a struct. An editable list has a + in its line, which also opens it.
    // BeginList returns whether it is open, and EndList is for when it was.
    //
    //   if (props::BeginList("Waypoints", points.size(), props::ListKind::Editable))
    //   {
    //       for (size_t index = 0; index < points.size(); ++index)
    //       {
    //           props::NextEntry(index);
    //           props::Vec3("", points[index], 0.05f);
    //       }
    //
    //       if (const std::optional<props::ListEdit> edit = props::EndList())
    //           Apply(points, *edit);
    //   }
    [[nodiscard]] bool BeginList(const char* label, std::optional<size_t> count, ListKind kind = ListKind::Fixed);
    std::optional<ListEdit> EndList();

    // The next row, or list, is an entry of the open editable list: its grip and number stand where its label would, and its
    // x after its value
    void NextEntry(size_t index);

    // A read-only row, for details such as a texture's size. Greyed like what is disabled, and the text can still be
    // selected and copied.
    void Text(const char* label, const char* value);
}
