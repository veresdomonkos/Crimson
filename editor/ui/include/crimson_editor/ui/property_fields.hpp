#pragma once
#include <cstddef>
#include <string>
#include <string_view>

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

    // Each returns true when the value changed, by editing or by a reset
    bool Float(const char* label, float& value, float speed, float min = 0.0f, float max = 0.0f, const float* reset = nullptr);
    bool Int(const char* label, int& value, float speed, int min = 0, int max = 0, const int* reset = nullptr);
    bool String(const char* label, std::string& value, const std::string* reset = nullptr);
    bool Slider(const char* label, float& value, float min, float max, const float* reset = nullptr, SliderScale scale = SliderScale::Linear);
    bool Floats(const char* label, float* values, int count, float speed, float min = 0.0f, float max = 0.0f, const float* reset = nullptr);
    bool Vec3(const char* label, glm::vec3& value, float speed, const glm::vec3* reset = nullptr);
    bool Color(const char* label, float* linearColor, int channels, const float* reset = nullptr);
    bool Checkbox(const char* label, bool& value, const bool* reset = nullptr);
    bool Combo(const char* label, int& value, const char* const* items, int count, const int* reset = nullptr);

    // A read-only row, for details such as a texture's size. The text is greyed, as nothing can change it, but it can still
    // be selected and copied.
    void Text(const char* label, std::string_view value);

    // A list's header row: its name in the label column, with a fold arrow in the gutter left of it so the name lines up
    // with the other labels, and how many entries it has beside it. The rows drawn while it is open are its entries, whose
    // labels are indented under the name so they read as part of it. The whole row is hovered and clicked to fold it. It is
    // open at first, and stays as it was left.
    //
    //   if (const props::List list("Slots", slots.size()); list)
    //   {
    //       props::Text("Slot 0", slots[0]);
    //   }
    class List
    {
    public:
        List(std::string_view label, size_t count);
        ~List();

        List(const List&) = delete;
        List& operator=(const List&) = delete;

        // Whether it is open, and its entries are to be drawn
        explicit operator bool() const { return m_open; }
    private:
        bool m_open;
        float m_entriesTop = 0.0f;
    };
}
