#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "drawn_rows.hpp"

#include "imgui_convert.hpp"
#include "theme_style.hpp"

#include "support/imgui_context.hpp"

using namespace crimson::editor::ui;

namespace
{
    // One frame with a props table in a window, for what draws in it
    struct Frame
    {
        crimson::tests::ImGuiContextGuard Imgui;

        float Width = 300.0f; // of the window
        float Height = 200.0f;

        Frame()
        {
            ImGui::GetIO().DisplaySize = ImVec2(400.0f, 300.0f);
            ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
            theme::Apply();
        }

        template <typename Draw>
        void Run(Draw&& draw)
        {
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
            ImGui::SetNextWindowSize(ImVec2(Width, Height));
            ImGui::Begin("Rig", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

            if (props::BeginRows("##Rows"))
            {
                draw();
                props::EndRows();
            }

            ImGui::End();
            ImGui::EndFrame();
        }
    };
}

TEST_CASE_METHOD(Frame, "The label column leaves the values their room", "[property fields]")
{
    CHECK(props::ClampLabelWidth(118.0f, 370.0f) == 118.0f);
    CHECK(props::ClampLabelWidth(10.0f, 370.0f) == 70.0f);
    CHECK(props::ClampLabelWidth(500.0f, 370.0f) == 220.0f);
    CHECK(props::ClampLabelWidth(118.0f, 150.0f) == 70.0f);
}

TEST_CASE("A number is written with its own digits, never as a power of ten", "[property fields]")
{
    CHECK(props::NumberText(0.0f) == "0");
    CHECK(props::NumberText(-0.0f) == "0");
    CHECK(props::NumberText(1.5f) == "1.5");
    CHECK(props::NumberText(0.1f) == "0.1");
    CHECK(props::NumberText(-141.254f) == "-141.254");
    CHECK(props::NumberText(0.0032f) == "0.0032");
    CHECK(props::NumberText(1250000.0f) == "1250000");
    CHECK(props::NumberText(1e-7f) == "0.0000001");
    CHECK(props::NumberText(1e20f) == "100000002004087734272"); // the float nearest to 1e20, whose digits are all as long

    // Whatever it is, the text reads back as the same float
    for (const float value : { 0.1f + 0.2f, 1.0f / 3.0f, -12504.436f, std::numeric_limits<float>::max(), std::numeric_limits<float>::denorm_min() })
    {
        const std::string text = props::NumberText(value);
        INFO(text);
        CHECK_FALSE(text.contains('e'));

        float read = 0.0f;
        std::from_chars(text.data(), text.data() + text.size(), read);
        CHECK(read == value);
    }
}

// The vertices of a number's text that are fainter than the text is, between two places
static int FadedVertices(float from = 0.0f, float to = 1000.0f)
{
    const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text);
    int faded = 0;

    for (const ImDrawVert& vertex : ImGui::FindWindowByName("Rig")->DrawList->VtxBuffer)
    {
        if ((vertex.col & ~IM_COL32_A_MASK) == (text & ~IM_COL32_A_MASK) && vertex.col >> IM_COL32_A_SHIFT < text >> IM_COL32_A_SHIFT
            && vertex.pos.x >= from && vertex.pos.x < to)
            ++faded;
    }

    return faded;
}

TEST_CASE_METHOD(Frame, "A number that doesn't fit its field is faded at the cut, and one that fits isn't", "[property fields]")
{
    float value = 0.0f;
    float width = 0.0f;
    std::string shown;
    int faded = 0;

    const auto draw = [&]
    {
        ImGui::SetNextItemWidth(width);
        ImGui::LogToBuffer();
        props::NumberField("##Number", value);
        shown = ImGui::GetCurrentContext()->LogBuffer.c_str();
        ImGui::LogFinish();
        faded = FadedVertices();
    };

    for (const float number : { 1250000.0f, -141.254f })
    {
        value = number;

        width = 40.0f;
        Run(draw);
        Run(draw);
        CHECK(shown.contains(props::NumberText(number)));
        CHECK(faded > 0);

        width = 200.0f;
        Run(draw);
        CHECK(shown.contains(props::NumberText(number)));
        CHECK(faded == 0);
    }
}

TEST_CASE_METHOD(Frame, "A vector's fields are equally wide, and equal values read the same in each", "[property fields]")
{
    glm::vec3 scale(0.005f);
    std::string text;
    const auto draw = [&]
    {
        ImGui::LogToBuffer();
        props::Vec3("Scale", scale, 0.1f);
        text = ImGui::GetCurrentContext()->LogBuffer.c_str();
        ImGui::LogFinish();
    };

    // Widths that don't divide by three, and ones at which the numbers only just fit
    for (Width = 190.0f; Width <= 290.0f; Width += 1.0f)
    {
        CAPTURE(Width);
        Run(draw);
        Run(draw);

        const ImRect value = props::DrawnRows().front().Value;

        // The fields are what the pointer finds across the row
        std::vector<float> starts;
        std::vector<float> widths;
        ImGuiID last = 0;

        for (float x = value.Min.x - 4.0f; x <= value.Max.x + 4.0f; x += 1.0f)
        {
            ImGui::GetIO().AddMousePosEvent(x + 0.5f, value.Max.y - 14.0f);
            Run(draw);
            Run(draw);

            const ImGuiID hovered = ImGui::GetCurrentContext()->HoveredIdPreviousFrame;
            if (hovered != 0 && hovered != last)
            {
                starts.push_back(x);
                widths.push_back(1.0f);
            }
            else if (hovered != 0)
            {
                widths.back() += 1.0f;
            }

            last = hovered;
        }

        REQUIRE(widths.size() == 3);
        CHECK(widths[0] == widths[1]);
        CHECK(widths[1] == widths[2]);

        // Cut off in all three or in none, and faded alike
        std::array<int, 3> faded{};
        Run([&]
        {
            draw();
            for (size_t i = 0; i < faded.size(); ++i)
                faded[i] = FadedVertices(starts[i], starts[i] + widths[i]);
        });

        CHECK(faded[0] == faded[1]);
        CHECK(faded[1] == faded[2]);
    }
}

// Where the X, Y and Z letters of a vector start, which is where their fields do
static std::array<float, 3> LetterStarts()
{
    constexpr std::array colors = { theme::AxisX, theme::AxisY, theme::AxisZ };
    std::array<float, 3> starts{ 10000.0f, 10000.0f, 10000.0f };

    for (const ImDrawVert& vertex : ImGui::FindWindowByName("Rig")->DrawList->VtxBuffer)
    {
        for (size_t i = 0; i < colors.size(); ++i)
        {
            if (vertex.col == ToImU32(colors[i]))
                starts[i] = std::min(starts[i], vertex.pos.x);
        }
    }

    return starts;
}

TEST_CASE_METHOD(Frame, "Nothing moves while a field of a vector is clicked, typed in, dragged or left", "[property fields]")
{
    const float scale = GENERATE(1.0f, 1.25f, 1.5f, 2.0f);
    const float panel = GENERATE(230.0f, 260.0f, 370.0f); // stacked under the label, and beside it
    CAPTURE(scale, panel);

    ImGui::GetIO().DisplaySize = ImVec2(1200.0f, 900.0f);
    theme::SetScale(scale);
    Width = std::round(panel * scale);
    Height = 600.0f;

    glm::vec3 value(1.5f);
    float below = 0.0f;
    std::array<float, 3> letters{};
    ImRect last;
    ImVec2 after;

    const auto frame = [&]
    {
        Run([&]
        {
            props::Vec3("Scale", value, 0.1f);
            last = ImGui::GetCurrentContext()->LastItemData.Rect;
            props::Float("Below", below, 0.1f);
            after = ImGui::GetCursorScreenPos();
            letters = LetterStarts();
        });
    };

    frame();
    frame();

    const std::array<float, 3> lettersBefore = letters;
    const ImRect lastBefore = last;
    const ImVec2 afterBefore = after;

    const auto check = [&](const char* when)
    {
        INFO(when);
        frame();
        CHECK(letters == lettersBefore);
        CHECK(last.Min.x == lastBefore.Min.x);
        CHECK(last.Min.y == lastBefore.Min.y);
        CHECK(last.Max.x == lastBefore.Max.x);
        CHECK(last.Max.y == lastBefore.Max.y);
        CHECK(after.y == afterBefore.y);
    };

    const auto mouse = [&](float x) { ImGui::GetIO().AddMousePosEvent(x, lastBefore.GetCenter().y); };
    const auto button = [&](bool down) { ImGui::GetIO().AddMouseButtonEvent(0, down); };

    for (size_t field = 0; field < lettersBefore.size(); ++field)
    {
        CAPTURE(field);
        const float x = lettersBefore[field] + 8.0f * scale;

        mouse(x);
        check("pointed at");
        button(true);
        check("pressed");
        button(false);
        check("let go");
        check("typing");
        REQUIRE(ImGui::GetCurrentContext()->TempInputId != 0);
        ImGui::GetIO().AddInputCharactersUTF8("123456.75");
        check("typed");
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, true);
        check("entered");
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, false);
        check("left");

        button(true);
        check("grabbed");
        mouse(x + 40.0f * scale);
        check("dragged");
        button(false);
        check("dropped");
    }
}

TEST_CASE_METHOD(Frame, "A single number's field and a slider's stay put, and so do the rows around them", "[property fields]")
{
    float single = 1.5f;
    float slid = 0.5f;
    std::array<ImRect, 2> fields;
    float end = 0.0f;

    const auto frame = [&]
    {
        Run([&]
        {
            props::Float("Single", single, 0.1f);
            fields[0] = ImGui::GetCurrentContext()->LastItemData.Rect;
            props::Slider("Slid", slid, { 0.0f, 1.0f });
            fields[1] = ImGui::GetCurrentContext()->LastItemData.Rect;
            end = ImGui::GetCursorScreenPos().y;
        });
    };

    frame();
    frame();
    const std::array<ImRect, 2> fieldsBefore = fields;
    const float endBefore = end;

    for (const ImRect& clicked : fieldsBefore)
    {
        ImGui::GetIO().AddMousePosEvent(clicked.GetCenter().x, clicked.GetCenter().y);
        frame();
        ImGui::GetIO().AddMouseButtonEvent(0, true);
        frame();
        ImGui::GetIO().AddMouseButtonEvent(0, false);
        frame();
        frame();
        REQUIRE(ImGui::GetCurrentContext()->TempInputId != 0);

        for (size_t i = 0; i < fields.size(); ++i)
        {
            CHECK(fields[i].Min.x == fieldsBefore[i].Min.x);
            CHECK(fields[i].Min.y == fieldsBefore[i].Min.y);
            CHECK(fields[i].Max.x == fieldsBefore[i].Max.x);
            CHECK(fields[i].Max.y == fieldsBefore[i].Max.y);
        }

        CHECK(end == endBefore);

        ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, true);
        frame();
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, false);
        frame();
    }
}

TEST_CASE_METHOD(Frame, "What is beside and under a number field stays put while it is typed in", "[property fields]")
{
    float value = 1.5f;
    ImVec2 field;
    ImVec2 beside;
    ImVec2 under;

    // Beside something taller, which makes the line higher than the field is
    const auto frame = [&]
    {
        Run([&]
        {
            ImGui::Dummy(ImVec2(10.0f, 60.0f));
            ImGui::SameLine();
            ImGui::SetNextItemWidth(80.0f);
            props::NumberField("##Value", value);
            field = ImGui::GetItemRectMin();
            ImGui::SameLine();
            beside = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(10.0f, 10.0f));
            under = ImGui::GetCursorScreenPos();
        });
    };

    frame();
    frame();
    const ImVec2 besideBefore = beside;
    const ImVec2 underBefore = under;

    ImGui::GetIO().AddMousePosEvent(field.x + 20.0f, field.y + 8.0f);
    frame();
    ImGui::GetIO().AddMouseButtonEvent(0, true);
    frame();
    ImGui::GetIO().AddMouseButtonEvent(0, false);
    frame();
    frame();
    REQUIRE(ImGui::GetCurrentContext()->TempInputId != 0);

    CHECK(beside.x == besideBefore.x);
    CHECK(beside.y == besideBefore.y);
    CHECK(under.y == underBefore.y);
}

TEST_CASE_METHOD(Frame, "A list keeps being open or folded from frame to frame", "[property fields]")
{
    std::vector<bool> open;

    for (int frame = 0; frame < 3; ++frame)
    {
        Run([&]
        {
            const bool isOpen = props::BeginList("Things", 2);
            open.push_back(isOpen);

            if (isOpen)
            {
                props::Text("First", "a");
                props::Text("Second", "b");
                static_cast<void>(props::EndList());
            }
        });
    }

    // Open at first, and it stays so
    CHECK(open == std::vector<bool>{ true, true, true });

}

TEST_CASE_METHOD(Frame, "A string has no length limit, and a read-only text keeps its value", "[property fields]")
{
    std::string text(301, 'x');
    bool changed = false;

    Run([&] { changed = props::String("Name", text); });
    CHECK_FALSE(changed);
    CHECK(text.size() == 301);

    // It is drawn without changing anything
    Run([&] { props::Text("Size", "1 x 1"); });
    CHECK(text.size() == 301);
}

namespace
{
    // One number field at the top left, which is used as a hand does: the mouse gets there, presses, moves and lets go
    struct FieldRig : Frame
    {
        float Value = 1.5f;
        props::NumberOptions Options{ .Speed = 0.125f };
        float Width = 80.0f;
        int Changes = 0;
        ImVec2 Middle;

        FieldRig()
        {
            Draw();
            Draw();
        }

        void Draw()
        {
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
            ImGui::SetNextWindowSize(ImVec2(Width, 200.0f));
            ImGui::Begin("Rig", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

            ImGui::SetNextItemWidth(Width);
            Changes += props::NumberField("##Value", Value, Options);
            Middle = ImVec2(ImGui::GetItemRectMin().x + Width * 0.5f, ImGui::GetItemRectMin().y + ImGui::GetFrameHeight() * 0.5f);

            ImGui::End();
            ImGui::EndFrame();
        }

        void Move(float x)
        {
            ImGui::GetIO().AddMousePosEvent(Middle.x + x, Middle.y);
            Draw();
        }

        void Button(bool down)
        {
            ImGui::GetIO().AddMouseButtonEvent(0, down);
            Draw();
        }

        void Key(ImGuiKey key)
        {
            ImGui::GetIO().AddKeyEvent(key, true);
            Draw();
            ImGui::GetIO().AddKeyEvent(key, false);
            Draw();
        }

        // Grabs the field and takes the mouse that far, without letting go
        void Drag(float distance)
        {
            Move(0.0f);
            Draw();
            Button(true);

            for (int step = 1; step <= 8; ++step)
                Move(distance * static_cast<float>(step) / 8.0f);
        }

        // Clicks, which selects the whole number, and types over it
        void Type(const char* text)
        {
            Move(0.0f);
            Draw();
            Button(true);
            Button(false);
            Draw();
            ImGui::GetIO().AddInputCharactersUTF8(text);
            Draw();
        }
    };
}

TEST_CASE_METHOD(FieldRig, "A drag changes a number, by ten times with Shift and a tenth with Alt", "[property fields]")
{
    Drag(40.0f);
    Button(false);
    const float plain = Value - 1.5f;
    REQUIRE(plain > 0.0f);

    const auto with = [&](ImGuiKey modifier)
    {
        Value = 1.5f;
        ImGui::GetIO().AddKeyEvent(modifier, true);
        Drag(40.0f);
        Button(false);
        ImGui::GetIO().AddKeyEvent(modifier, false);
        Draw();
        return Value - 1.5f;
    };

    CHECK(std::abs(with(ImGuiMod_Shift) - plain * 10.0f) < 0.01f);
    CHECK(std::abs(with(ImGuiMod_Alt) - plain * 0.1f) < 0.01f);
}

TEST_CASE_METHOD(FieldRig, "A click types a number, with a point or a comma", "[property fields]")
{
    Type("2,25");
    Key(ImGuiKey_Enter);
    CHECK(Value == 2.25f);

    Type("-3.5");
    Key(ImGuiKey_Enter);
    CHECK(Value == -3.5f);

    SECTION("What isn't a number changes nothing")
    {
        Type("x");
        Key(ImGuiKey_Enter);
        CHECK(Value == -3.5f);
    }

    SECTION("A typed one is held to the range only where that is asked for")
    {
        Options.Range = props::NumberRange(0.0f, 1.0f);
        Type("7");
        Key(ImGuiKey_Enter);
        CHECK(Value == 7.0f);

        Options.ClampTyped = true;
        Type("8");
        Key(ImGuiKey_Enter);
        CHECK(Value == 1.0f);
    }
}

TEST_CASE_METHOD(FieldRig, "Escape brings back the number from before", "[property fields]")
{
    Value = 0.1f;

    SECTION("While it is typed")
    {
        Type("25");
        CHECK(Value == 25.0f);
        Key(ImGuiKey_Escape);
    }

    SECTION("While it is dragged, also if the mouse still moves")
    {
        Drag(40.0f);
        CHECK(Value != 0.1f);
        Key(ImGuiKey_Escape);
        Move(60.0f);
        Button(false);
    }

    CHECK(Value == 0.1f);
}

TEST_CASE_METHOD(FieldRig, "What a field rounds is only what it shows", "[property fields]")
{
    Value = 1.23456789f;
    Width = 30.0f;
    const float before = Value;

    // Drawn, pointed at, and left as it was after a click
    Draw();
    Move(0.0f);
    Draw();
    Button(true);
    Button(false);
    Key(ImGuiKey_Enter);

    CHECK(Value == before);
    CHECK(Changes == 0);
}

TEST_CASE_METHOD(Frame, "A row's label says what it is for, and its whole name when it is cut off", "[property fields]")
{
    float value = 0.0f;
    ImVec2 top;

    const auto draw = [&]
    {
        top = ImGui::GetCursorScreenPos();
        props::NextTooltip("How far it goes");
        props::Float("A name that is far too long for its column", value, 0.1f);
    };

    Run(draw);
    ImGui::GetIO().AddMousePosEvent(top.x + 40.0f, top.y + 16.0f);

    // Past the tooltip's delay
    for (int frame = 0; frame < 90; ++frame)
        Run(draw);

    const auto& windows = ImGui::GetCurrentContext()->Windows;
    CHECK(std::ranges::any_of(windows, [](const ImGuiWindow* window) { return window->Active && std::string_view(window->Name).starts_with("##Tooltip"); }));
}

TEST_CASE_METHOD(Frame, "Dragging the edge of the label column moves the values of every row", "[property fields]")
{
    float first = 0.0f;
    float second = 0.0f;
    ImVec2 top;
    float values[2] = {};

    const auto draw = [&]
    {
        top = ImGui::GetCursorScreenPos();

        if (!props::BeginRows("##Rows"))
            return;

        props::Float("First", first, 0.1f);
        props::Float("Second", second, 0.1f);
        props::EndRows();

        values[0] = props::DrawnRows().front().Value.Min.x;
        values[1] = props::DrawnRows().back().Value.Min.x;
    };

    Run(draw);
    Run(draw);
    const float before = values[0];

    const auto mouse = [&](float x, bool down)
    {
        ImGui::GetIO().AddMousePosEvent(x, top.y + 16.0f);
        Run(draw);
        ImGui::GetIO().AddMouseButtonEvent(0, down);
        Run(draw);
    };

    mouse(before - 4.0f, false);
    mouse(before - 4.0f, true);
    mouse(before + 16.0f, true);
    Run(draw);

    CHECK(values[0] == before + 20.0f);
    CHECK(values[1] == values[0]);
    CHECK(first == 0.0f);

    // It is the same in every panel from now on, so put back for the tests after this one
    mouse(before - 4.0f, true);
    Run(draw);
    CHECK(values[0] == before);
    mouse(before - 4.0f, false);
}
