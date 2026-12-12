#include <catch2/catch_test_macros.hpp>

#include <string>

#include <imgui.h>
#include <imgui_internal.h>

#include "crimson_editor/ui/property_fields.hpp"
#include "theme_style.hpp"

#include "support/imgui_context.hpp"

using namespace crimson::editor::ui;

namespace
{
    // A frame of ImGui without a GPU, with a table of rows to draw
    struct FieldRig
    {
        crimson::tests::ImGuiContextGuard Imgui;

        FieldRig()
        {
            ImGui::GetIO().DisplaySize = ImVec2(400.0f, 300.0f);
            ImGui::GetIO().DeltaTime = 1.0f / 60.0f;

            // Text is drawn with the theme's fonts, which belong to the context they were made in
            theme::Apply();
        }

        template <typename Draw>
        void Frame(Draw&& draw)
        {
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
            ImGui::SetNextWindowSize(ImVec2(300.0f, 200.0f));
            ImGui::Begin("Rig", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

            if (props::BeginTable("##Fields"))
            {
                draw();
                props::EndTable();
            }

            ImGui::End();
            ImGui::EndFrame();
        }

        // Gives the keyboard to the field the first frame draws, and types one character at the end of its text on the last.
        // Taking the keyboard selects the text, so End deselects it first.
        template <typename Draw>
        void TypeInto(Draw&& draw)
        {
            for (int frame = 0; frame < 6; ++frame)
            {
                if (frame == 3)
                    ImGui::GetIO().AddKeyEvent(ImGuiKey_End, true);

                if (frame == 4)
                    ImGui::GetIO().AddKeyEvent(ImGuiKey_End, false);

                if (frame == 5)
                    ImGui::GetIO().AddInputCharacter('x');

                Frame([&]
                {
                    if (frame == 0)
                        ImGui::SetKeyboardFocusHere();

                    draw();
                });
            }
        }
    };
}

TEST_CASE_METHOD(FieldRig, "A string field takes more than 255 characters", "[property fields]")
{
    std::string value(300, 'a');

    TypeInto([&] { props::String("Name", value); });

    CHECK(value.size() == 301);
    CHECK(value.back() == 'x');
}

TEST_CASE_METHOD(FieldRig, "A string field that is looked at keeps its text", "[property fields]")
{
    std::string value(300, 'a');
    bool changed = false;

    for (int frame = 0; frame < 3; ++frame)
        Frame([&] { changed = props::String("Name", value) || changed; });

    CHECK_FALSE(changed);
    CHECK(value == std::string(300, 'a'));
}

TEST_CASE_METHOD(FieldRig, "Read-only text can be selected but not changed", "[property fields]")
{
    const std::string value = "Program";
    ImGuiItemFlags flags = 0;
    ImGuiID active = 0;

    TypeInto([&]
    {
        props::Text("Name", value);

        const ImGuiContext& context = *ImGui::GetCurrentContext();
        flags = context.LastItemData.ItemFlags;
        active = context.ActiveId;
    });

    CHECK(value == "Program");

    // Greyed, but not a disabled item, which would take the selection away
    CHECK((flags & ImGuiItemFlags_Disabled) == 0);
    CHECK(active != 0);
}

TEST_CASE_METHOD(FieldRig, "A list is open at first, and its entries are rows under it", "[property fields]")
{
    bool open = false;
    bool entryDrawn = false;

    Frame([&]
    {
        const props::List list("Slots", 1);
        open = static_cast<bool>(list);

        if (list)
        {
            props::Text("Slot 0", "Default");
            entryDrawn = true;
        }
    });

    CHECK(open);
    CHECK(entryDrawn);
}

TEST_CASE_METHOD(FieldRig, "Clicking anywhere on a list's header row folds it", "[property fields]")
{
    bool open = true;
    ImVec2 count{};

    const auto draw = [&]
    {
        const props::List list("Slots", 1);
        open = static_cast<bool>(list);

        // The entry count, in the value column, is the last item the header draws
        count = ImGui::GetItemRectMin();

        if (list)
            props::Text("Slot 0", "Default");
    };

    Frame(draw);
    REQUIRE(open);

    ImGuiIO& io = ImGui::GetIO();
    io.AddMousePosEvent(count.x + 2.0f, count.y + 2.0f);
    Frame(draw);

    io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    Frame(draw);

    io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    Frame(draw);
    Frame(draw);

    CHECK_FALSE(open);
}
