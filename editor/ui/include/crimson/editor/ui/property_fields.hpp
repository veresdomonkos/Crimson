#pragma once
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <utility>

#include <glm/vec3.hpp>

namespace crimson::editor::ui::props
{
    enum class SliderScale
    {
        Linear,
        Logarithmic
    };

    // The Inspector's rows: a label in a column on the left, and the value filling the rest of the row. Every field
    // takes what it resets to, or nothing if it can't be reset. Right-clicking a row's label or its value offers
    // "Reset to default". Vector fields mark their axes with a thin colored stripe, which is only drawn.
    //
    //   if (props::BeginTable("Transform"))
    //   {
    //       props::Vec3("Position", transform.Position, 0.05f, &kDefaults.Position);
    //       props::EndTable();
    //   }

    // The width of the label column of a table with this much room: two fifths of it, kept between a few letters and a good
    // many, so a wide Inspector doesn't leave the values far from their names
    [[nodiscard]] float LabelColumnWidth(float available);

    bool BeginTable(const char* id);
    void EndTable();

    // For a row the fields below don't cover: BeginRow, then the widgets, each followed by ResetTarget if
    // right-clicking it should offer the reset, then EndRow. EndRow returns true when the reset was picked.
    void BeginRow(const char* label);
    void ResetTarget();
    bool EndRow(bool resettable);

    // A slider drawn as a track with a handle, and a number field next to it that shows the value and takes a typed one,
    // filling the current item width. It is used by Slider, and on its own in rows outside a props table. The format is
    // the field's, and a typed value is clamped to [min, max]. Returns true when either changed the value.
    bool SliderField(float& value, float min, float max, const char* format = "%.3f", SliderScale scale = SliderScale::Linear);

    // The least and the most a number can be
    using NumberRange = std::pair<float, float>;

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

    // A list with its name and how many entries it has in a row of the table, which folds. While it is open the entries,
    // each a row of their own a step in, sit on a tint. BeginList returns whether it is open, and EndList is for when it was.
    // Without a count it is a group, like the fields of a struct.
    [[nodiscard]] bool BeginList(const char* label, std::optional<size_t> count);
    void EndList();

    // A read-only row, for details such as a texture's size. Greyed like what is disabled, and the text can still be
    // selected and copied.
    void Text(const char* label, const char* value);
}
