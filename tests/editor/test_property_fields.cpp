#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include <imgui.h>

#include "crimson_editor/ui/editor_theme.hpp"
#include "crimson_editor/ui/property_fields.hpp"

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

            if (props::BeginTable("##Rows"))
            {
                draw();
                props::EndTable();
            }

            ImGui::End();
            ImGui::EndFrame();
        }
    };
}

TEST_CASE_METHOD(Frame, "The label column is two fifths of the width, kept between a few letters and a good many", "[property fields]")
{
    // The font is only there in a frame
    ImGui::NewFrame();
    const float letter = ImGui::GetFontSize();

    CHECK(props::LabelColumnWidth(300.0f) == 120.0f);
    CHECK(props::LabelColumnWidth(400.0f) == 160.0f);

    // Narrow and wide panels are held to the limits
    CHECK(props::LabelColumnWidth(10.0f) == letter * 5.0f);
    CHECK(props::LabelColumnWidth(100000.0f) == letter * 14.0f);
    ImGui::EndFrame();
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
                props::EndList();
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
