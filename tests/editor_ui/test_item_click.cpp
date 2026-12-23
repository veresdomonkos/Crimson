#include <catch2/catch_test_macros.hpp>

#include <imgui.h>

#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/widgets.hpp"

#include "support/imgui_context.hpp"

namespace ui = crimson::editor::ui;

namespace
{
    constexpr ImVec2 kOnIt(60.0f, 25.0f);
    constexpr ImVec2 kBesideIt(60.0f, 90.0f);

    // How many times an item was clicked after the mouse was pressed at one place and let go at another
    int ClicksFor(bool disabled, bool whenDisabled, const ImVec2& press, const ImVec2& release)
    {
        const crimson::tests::ImGuiContextGuard context;
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(400.0f, 300.0f);
        io.DeltaTime = 1.0f / 60.0f;

        int clicks = 0;
        const auto frame = [&]
        {
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
            ImGui::SetNextWindowSize(ImVec2(300.0f, 200.0f));
            ImGui::Begin("Rig", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
            {
                const ui::Disabled scope(disabled);
                ui::HitArea("Item", glm::vec2(120.0f, 40.0f));
                clicks += ui::item::PressedAndReleased(whenDisabled) ? 1 : 0;
            }
            ImGui::End();
            ImGui::EndFrame();
        };

        io.AddMousePosEvent(press.x, press.y);
        frame();
        frame();
        io.AddMouseButtonEvent(0, true);
        frame();
        io.AddMousePosEvent(release.x, release.y);
        frame();
        io.AddMouseButtonEvent(0, false);
        frame();
        frame();
        return clicks;
    }
}

TEST_CASE("A click is pressed and let go on the item, and one that is disabled has it only where that is asked for", "[item click]")
{
    CHECK(ClicksFor(false, false, kOnIt, kOnIt) == 1);
    CHECK(ClicksFor(true, true, kOnIt, kOnIt) == 1);
    CHECK(ClicksFor(true, false, kOnIt, kOnIt) == 0);

    for (const bool disabled : { false, true })
    {
        CHECK(ClicksFor(disabled, true, kBesideIt, kOnIt) == 0);
        CHECK(ClicksFor(disabled, true, kOnIt, kBesideIt) == 0);
    }
}
