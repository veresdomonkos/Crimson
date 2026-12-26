#include <catch2/catch_test_macros.hpp>

#include <imgui.h>

#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/widgets.hpp"
#include "look.hpp"
#include "surface.hpp"

#include "support/imgui_context.hpp"

using namespace crimson::editor::ui;

namespace
{
    // The state of the last of the items drawn, with the pointer on the first line of the window
    template <typename Draw>
    ItemState StateUnderPointer(Draw draw)
    {
        const crimson::tests::ImGuiContextGuard context;
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(400.0f, 300.0f);
        io.DeltaTime = 1.0f / 60.0f;
        io.AddMousePosEvent(12.0f, 12.0f);

        ItemState state;
        for (int frame = 0; frame < 3; ++frame)
        {
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
            ImGui::SetNextWindowSize(ImVec2(300.0f, 200.0f));
            ImGui::Begin("Rig", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
            draw();
            state = LastItemState();
            ImGui::End();
            ImGui::EndFrame();
        }

        return state;
    }
}

TEST_CASE("Only what can be pressed lights up", "[surface]")
{
    CHECK(StateUnderPointer([] { static_cast<void>(Button("Button")); }).Hovered);
    CHECK_FALSE(StateUnderPointer([] { Text("A label"); }).Hovered);

    const ItemState disabled = StateUnderPointer([]
    {
        const Disabled scope(true);
        static_cast<void>(Button("Button"));
    });
    CHECK_FALSE(disabled.Hovered);
    CHECK_FALSE(disabled.Enabled);
    CHECK_FALSE(SurfaceFill(Surface::Row, { .Hovered = true, .Enabled = false }).has_value());
}

TEST_CASE("A selected surface stays selected under the pointer", "[surface]")
{
    for (const Surface surface : { Surface::Row, Surface::MenuLine, Surface::Button, Surface::Tool, Surface::Tile, Surface::Part })
    {
        INFO(static_cast<int>(surface));
        const std::optional<Color> fill = SurfaceFill(surface, { .Hovered = true, .Held = true, .Selected = true });
        REQUIRE(fill.has_value());
        CHECK(fill->R == look::Selection.R);
        CHECK(fill->G == look::Selection.G);
        CHECK(fill->B == look::Selection.B);
    }
}
