#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "drawn_rows.hpp"

#include "theme_style.hpp"

#include "support/imgui_context.hpp"

using namespace crimson::editor::ui;

namespace
{
    // One frame with a props table in a window, for what draws in it
    struct Frame
    {
        crimson::tests::ImGuiContextGuard Imgui;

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
            ImGui::SetNextWindowSize(ImVec2(300.0f, 200.0f));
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

TEST_CASE("A number is shown with what fits", "[property fields]")
{
    // Each character is as wide as the next
    const auto fit = [](double value, float characters)
    {
        return props::FitNumber(value, characters, [](std::string_view text) { return static_cast<float>(text.size()); });
    };

    CHECK(fit(0.0, 8) == "0");
    CHECK(fit(-0.0, 8) == "0");
    CHECK(fit(-0.0001, 8) == "0");
    CHECK(fit(1.5, 8) == "1.5");
    CHECK(fit(0.1f, 8) == "0.1");
    CHECK(fit(-12504.436, 16) == "-12504.436");

    // Fewer decimals first
    CHECK(fit(-12504.436, 8) == "-12504.4");
    CHECK(fit(-12504.436, 6) == "-12504");

    // Then as a power of ten, rather than cut off
    CHECK(fit(123456789.0, 16) == "123456789");
    CHECK(fit(123456789.0, 5) == "1.2e8");
    CHECK(fit(-0.000012, 3) == "0");
    CHECK(fit(1e20, 6) == "1.0e20");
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
            ImGui::SetNextWindowSize(ImVec2(300.0f, 200.0f));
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
